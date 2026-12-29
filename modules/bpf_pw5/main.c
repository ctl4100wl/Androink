/*
 * bpf_pw5.ko: eBPF for the Kindle Paperwhite 5, whose kernel has the interpreter but not bpf(2).
 *
 * /dev/pw5bpf takes the arguments of bpf(2) as an ioctl, so the kernel itself is not patched.
 * This kernel has no cgroup hooks either. Programs "attached to a cgroup" run from netfilter
 * instead, for the whole machine; the cgroup given is ignored.
 */
#define pr_fmt(fmt) "bpf_pw5: " fmt
#include <linux/module.h>
#include <linux/filter.h>
#include <linux/fs.h>
#include <linux/miscdevice.h>
#include <linux/netfilter_ipv4.h>
#include <linux/netfilter_ipv6.h>
#include <linux/skbuff.h>
#include <linux/uaccess.h>
#include <linux/workqueue.h>
#include <linux/netfilter/xt_socket.h>
#include <net/net_namespace.h>
#include <net/inet_sock.h>
#include <net/sock.h>
#include "bpf_pw5.h"

/* Off: programs only count. A program's "drop" is ignored, so nothing can cut the Kindle off. */
static bool enforce;
module_param(enforce, bool, 0644);
MODULE_PARM_DESC(enforce, "let attached programs drop packets (default: only count)");

static struct bpf_prog __rcu *attached[__MAX_BPF_ATTACH_TYPE];
static DEFINE_MUTEX(attach_lock);

static int replace_prog(u32 type, struct bpf_prog *prog)
{
	struct bpf_prog *old;

	mutex_lock(&attach_lock);
	old = rcu_dereference_protected(attached[type], lockdep_is_held(&attach_lock));
	rcu_assign_pointer(attached[type], prog);
	mutex_unlock(&attach_lock);
	if (old)
		bpf_prog_put(old);	/* frees after a grace period */
	return prog || old ? 0 : -ENOENT;
}

int pw5_prog_attach(const union bpf_attr *attr)
{
	struct bpf_prog *prog;

	if (attr->attach_type >= __MAX_BPF_ATTACH_TYPE)
		return -EINVAL;
	prog = bpf_prog_get_type(attr->attach_bpf_fd, BPF_PROG_TYPE_CGROUP_SKB);
	if (IS_ERR(prog))
		return PTR_ERR(prog);
	return replace_prog(attr->attach_type, prog);
}

int pw5_prog_detach(const union bpf_attr *attr)
{
	if (attr->attach_type >= __MAX_BPF_ATTACH_TYPE)
		return -EINVAL;
	return replace_prog(attr->attach_type, NULL);
}

static unsigned int run_prog(struct sk_buff *skb, struct sock *sk, enum bpf_attach_type type)
{
	unsigned int ret = NF_ACCEPT;
	struct bpf_prog *prog;

	if (!sk || !sk_fullsock(sk))
		return NF_ACCEPT;
	rcu_read_lock();
	prog = rcu_dereference(attached[type]);
	if (prog) {
		unsigned int offset = skb->data - skb_network_header(skb);
		struct sock *save_sk = skb->sk;

		skb->sk = sk;
		__skb_push(skb, offset);
		if (bpf_prog_run_save_cb(prog, skb) != 1 && enforce)
			ret = NF_DROP;
		__skb_pull(skb, offset);
		skb->sk = save_sk;
	}
	rcu_read_unlock();
	return ret;
}

static unsigned int hook_out(void *priv, struct sk_buff *skb, const struct nf_hook_state *state)
{
	return run_prog(skb, skb_to_full_sk(skb), BPF_CGROUP_INET_EGRESS);
}

static unsigned int hook_in(void *priv, struct sk_buff *skb, const struct nf_hook_state *state)
{
	struct sock *sk = skb->sk, *found = NULL;
	unsigned int ret;

	if (!rcu_access_pointer(attached[BPF_CGROUP_INET_INGRESS]))
		return NF_ACCEPT;
	if (!sk) {	/* usual for UDP and for the first packet of a connection */
		if (state->pf == NFPROTO_IPV4)
			found = xt_socket_lookup_slow_v4(state->net, skb, state->in);
#if IS_ENABLED(CONFIG_IPV6)
		else
			found = xt_socket_lookup_slow_v6(state->net, skb, state->in);
#endif
		sk = found;
	}
	ret = run_prog(skb, sk ? sk_to_full_sk(sk) : NULL, BPF_CGROUP_INET_INGRESS);
	if (found)
		sock_gen_put(found);
	return ret;
}

static struct nf_hook_ops hooks[] = {
	{ .hook = hook_out, .pf = NFPROTO_IPV4, .hooknum = NF_INET_POST_ROUTING, .priority = NF_IP_PRI_LAST },
	{ .hook = hook_in,  .pf = NFPROTO_IPV4, .hooknum = NF_INET_LOCAL_IN,     .priority = NF_IP_PRI_LAST },
#if IS_ENABLED(CONFIG_IPV6)
	{ .hook = hook_out, .pf = NFPROTO_IPV6, .hooknum = NF_INET_POST_ROUTING, .priority = NF_IP6_PRI_LAST },
	{ .hook = hook_in,  .pf = NFPROTO_IPV6, .hooknum = NF_INET_LOCAL_IN,     .priority = NF_IP6_PRI_LAST },
#endif
};

static long pw5dev_ioctl(struct file *file, unsigned int cmd, unsigned long arg)
{
	struct pw5_bpf_call c;

	if (cmd != PW5_BPF_CALL)
		return -ENOTTY;
	if (copy_from_user(&c, (void __user *)arg, sizeof(c)))
		return -EFAULT;
	return pw5_bpf_call(c.cmd, (union bpf_attr __user *)(unsigned long)c.attr, c.size);
}

static const struct file_operations dev_fops = {
	.owner = THIS_MODULE,
	.unlocked_ioctl = pw5dev_ioctl,
};

static struct miscdevice dev = {
	.minor = MISC_DYNAMIC_MINOR,
	.name = "pw5bpf",
	.fops = &dev_fops,
	.mode = 0666,
};

static void drain(void)
{
	/* freeing goes RCU -> system_wq -> RCU, and all of it is code of this module */
	rcu_barrier();
	flush_workqueue(system_wq);
	rcu_barrier();
	flush_workqueue(system_wq);
}

static int __init bpf_pw5_init(void)
{
	int err;

	pw5_register_htab();
	pw5_register_array();
	pw5_register_prog_types();
	err = pw5_bpffs_init();
	if (err)
		return err;
	err = nf_register_net_hooks(&init_net, hooks, ARRAY_SIZE(hooks));
	if (err)
		goto fs;
	err = misc_register(&dev);
	if (err)
		goto nf;
	pr_info("ready%s\n", enforce ? ", programs may drop packets" : "");
	return 0;
nf:
	nf_unregister_net_hooks(&init_net, hooks, ARRAY_SIZE(hooks));
fs:
	pw5_bpffs_exit();
	return err;
}

static void __exit bpf_pw5_exit(void)
{
	misc_deregister(&dev);
	nf_unregister_net_hooks(&init_net, hooks, ARRAY_SIZE(hooks));
	replace_prog(BPF_CGROUP_INET_INGRESS, NULL);
	replace_prog(BPF_CGROUP_INET_EGRESS, NULL);
	pw5_bpffs_exit();
	drain();
}

module_init(bpf_pw5_init);
module_exit(bpf_pw5_exit);
MODULE_LICENSE("GPL v2");
MODULE_DESCRIPTION("eBPF maps, verifier and traffic programs for the Kindle Paperwhite 5");
