/* Shared by the parts of bpf_pw5.ko, and the /dev/pw5bpf interface */
#ifndef BPF_PW5_H
#define BPF_PW5_H
#include <linux/types.h>
#include <linux/ioctl.h>

/* The three arguments of bpf(2). The ioctl returns what bpf(2) would. */
struct pw5_bpf_call {
	__u32 cmd;
	__u32 size;
	__u64 attr;
};
#define PW5_BPF_CALL _IOW('B', 0x51, struct pw5_bpf_call)

/* newer than this kernel's headers */
#define PW5_F_RDONLY (1U << 3)
#define PW5_F_WRONLY (1U << 4)

#ifdef __KERNEL__
#include <linux/bpf.h>
long pw5_bpf_call(int cmd, union bpf_attr __user *uattr, unsigned int size);
int pw5_map_new_fd(struct bpf_map *map, int flags);
int pw5_obj_get_user(const char __user *pathname, int flags);
int pw5_prog_attach(const union bpf_attr *attr);
int pw5_prog_detach(const union bpf_attr *attr);
int pw5_register_htab(void);
int pw5_register_array(void);
int pw5_bpffs_init(void);
void pw5_bpffs_exit(void);
void pw5_register_prog_types(void);
#endif
#endif
