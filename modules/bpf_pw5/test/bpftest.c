/* Test of bpf_pw5.ko. Runs as PID 1 in QEMU on the Kindle's kernel source, or by hand as root.
 * usage: bpftest <module.ko> <netd.o>. Loads Android's netd.o the way Android's loader does. */
#include <arpa/inet.h>
#include <elf.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/bpf.h>
#include <net/if.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mount.h>
#include <sys/reboot.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <unistd.h>
#include "../bpf_pw5.h"

static int dev = -1, fails, passes;
#define OK(c, ...) do { int ok_ = !!(c); printf("%s ", ok_ ? "PASS" : "FAIL"); printf(__VA_ARGS__); if (!ok_) printf(" (errno %d %s)", errno, strerror(errno)); printf("\n"); ok_ ? passes++ : fails++; } while (0)
/* room for fields newer than the toolchain's headers */
union A { union bpf_attr a; struct { __u64 path; __u32 fd, flags; } obj; char pad[120]; };
static int bpf(int cmd, union A *a) { struct pw5_bpf_call c = { cmd, sizeof(*a), (unsigned long)a }; return ioctl(dev, PW5_BPF_CALL, &c); }
static __u64 P(const void *p) { return (unsigned long)p; }
static int mk(int type, int k, int v, int n) { union A a = {0}; a.a.map_type = type; a.a.key_size = k; a.a.value_size = v; a.a.max_entries = n; return bpf(BPF_MAP_CREATE, &a); }
static int el(int cmd, int fd, const void *k, void *v, __u64 fl) { union A a = {0}; a.a.map_fd = fd; a.a.key = P(k); a.a.value = P(v); a.a.flags = cmd == BPF_MAP_UPDATE_ELEM ? fl : 0; return bpf(cmd, &a); }
static int pin(int fd, const char *p) { union A a = {0}; a.obj.path = P(p); a.obj.fd = fd; return bpf(BPF_OBJ_PIN, &a); }
static int get(const char *p, int fl) { union A a = {0}; a.obj.path = P(p); a.obj.flags = fl; return bpf(BPF_OBJ_GET, &a); }
static char vlog[1 << 20];
static int load(int type, const void *in, int n) { union A a = {0}; vlog[0] = 0; a.a.prog_type = type; a.a.insns = P(in); a.a.insn_cnt = n; a.a.license = P("Apache 2.0"); int r = bpf(BPF_PROG_LOAD, &a); if (r >= 0) return r; /* like Android: ask for the log only when it failed */ int e = errno; a.a.log_buf = P(vlog); a.a.log_size = sizeof(vlog); a.a.log_level = 1; bpf(BPF_PROG_LOAD, &a); errno = e; return -1; }
static int attach(int cmd, int type, int fd) { union A a = {0}; a.a.attach_type = type; a.a.attach_bpf_fd = fd; return bpf(cmd, &a); }

struct mapdef { unsigned type, key_size, value_size, max_entries, map_flags, pad1, pad2; };
static struct { char name[64]; int fd; } maps[32]; static int nmaps;
static int mapfd(const char *n) { for (int i = 0; i < nmaps; i++) if (!strcmp(maps[i].name, n)) return maps[i].fd; return -1; }
static int prog_in = -1, prog_eg = -1;

static void load_elf(const char *path)
{
	static char b[1 << 20]; int fd = open(path, O_RDONLY), n = read(fd, b, sizeof(b)); close(fd);
	Elf64_Ehdr *e = (void *)b; Elf64_Shdr *s = (void *)(b + e->e_shoff); const char *ss = b + s[e->e_shstrndx].sh_offset;
	Elf64_Sym *sym = NULL; int nsym = 0, mi = -1; const char *st = NULL;
	OK(n > 0 && e->e_machine == 247, "read %s, %d bytes, eBPF object", path, n);
	for (int i = 0; i < e->e_shnum; i++) { if (s[i].sh_type == SHT_SYMTAB) { sym = (void *)(b + s[i].sh_offset); nsym = s[i].sh_size / sizeof(*sym); st = b + s[s[i].sh_link].sh_offset; } if (!strcmp(ss + s[i].sh_name, "maps")) mi = i; }
	for (int i = 0; i < nsym; i++) if (sym[i].st_shndx == mi && (sym[i].st_info & 15) != STT_SECTION) {
		struct mapdef *d = (void *)(b + s[mi].sh_offset + sym[i].st_value); char p[128];
		int m = mk(d->type, d->key_size, d->value_size, d->max_entries);
		snprintf(maps[nmaps].name, 64, "%s", st + sym[i].st_name); maps[nmaps++].fd = m;
		snprintf(p, sizeof(p), "/sys/fs/bpf/map_netd_%s", st + sym[i].st_name);
		OK(m >= 0 && pin(m, p) == 0, "map %s created and pinned", st + sym[i].st_name);
	}
	for (int i = 0; i < e->e_shnum; i++) {
		const char *nm = ss + s[i].sh_name; int type = !strncmp(nm, "cgroupskb/", 10) ? BPF_PROG_TYPE_CGROUP_SKB : !strncmp(nm, "skfilter/", 9) ? BPF_PROG_TYPE_SOCKET_FILTER : -1;
		if (type < 0 || s[i].sh_type != SHT_PROGBITS) continue;
		struct bpf_insn *in = (void *)(b + s[i].sh_offset);
		for (int r = 0; r < e->e_shnum; r++) if (s[r].sh_type == SHT_REL && s[r].sh_info == i) { Elf64_Rel *rl = (void *)(b + s[r].sh_offset);
			for (unsigned k = 0; k < s[r].sh_size / sizeof(*rl); k++) { struct bpf_insn *x = &in[rl[k].r_offset / 8]; x->imm = mapfd(st + sym[ELF64_R_SYM(rl[k].r_info)].st_name); x->src_reg = BPF_PSEUDO_MAP_FD; } }
		int p = load(type, in, s[i].sh_size / 8);
		OK(p >= 0, "verifier accepts %s, %d instructions", nm, (int)(s[i].sh_size / 8));
		if (p < 0) printf("%s\n", vlog + (strlen(vlog) > 1500 ? strlen(vlog) - 1500 : 0));
		if (!strcmp(nm, "cgroupskb/ingress/stats")) prog_in = p; if (!strcmp(nm, "cgroupskb/egress/stats")) prog_eg = p;
	}
}

struct stats { __u64 rxp, rxb, txp, txb; };
/* as an app: 5 UDP packets of 100 bytes to ourselves, and one TCP connection with 1000 bytes */
static int traffic(int uid, int fam)
{
	pid_t c = fork(); int s; if (c) { waitpid(c, &s, 0); return WEXITSTATUS(s); }
	if (setgid(uid) || setuid(uid)) _exit(9);
	alarm(8);
	struct sockaddr_storage ss = {0}; socklen_t l; char b[1000] = {0};
	if (fam == AF_INET) { struct sockaddr_in *a = (void *)&ss; a->sin_family = fam; a->sin_addr.s_addr = htonl(INADDR_LOOPBACK); l = sizeof(*a); }
	else { struct sockaddr_in6 *a = (void *)&ss; a->sin6_family = fam; a->sin6_addr = in6addr_loopback; l = sizeof(*a); }
	int r = socket(fam, SOCK_DGRAM, 0), t = socket(fam, SOCK_DGRAM, 0);
	if (bind(r, (void *)&ss, l)) _exit(2); getsockname(r, (void *)&ss, &l);
	fcntl(r, F_SETFL, O_NONBLOCK); int got = 0;
	for (int i = 0; i < 5; i++) { sendto(t, b, 100, 0, (void *)&ss, l); usleep(2000); if (recv(r, b, 1000, 0) == 100) got++; }
	int ls = socket(fam, SOCK_STREAM, 0); if (fam == AF_INET) ((struct sockaddr_in *)&ss)->sin_port = 0; else ((struct sockaddr_in6 *)&ss)->sin6_port = 0;
	if (bind(ls, (void *)&ss, l) || listen(ls, 1)) _exit(3); getsockname(ls, (void *)&ss, &l);
	int x = socket(fam, SOCK_STREAM, 0); fcntl(x, F_SETFL, O_NONBLOCK); connect(x, (void *)&ss, l); usleep(20000);
	fcntl(ls, F_SETFL, O_NONBLOCK); int y = accept(ls, 0, 0); int tcp = y >= 0 && write(x, b, 1000) == 1000 && (usleep(20000), read(y, b, 1000)) == 1000;
	_exit(got == 5 && tcp ? 0 : got == 0 && !tcp ? 7 : 5);
}

int main(int argc, char **argv)
{
	int init = getpid() == 1; const char *ko = argc > 1 ? argv[1] : "/bpf_pw5.ko", *obj = argc > 2 ? argv[2] : "/netd.o";
	if (init) {
		mkdir("/proc", 0755); mkdir("/sys", 0755); mkdir("/dev", 0755); mount("devtmpfs", "/dev", "devtmpfs", 0, "");
		int c = open("/dev/console", O_RDWR); if (c >= 0) { dup2(c, 0); dup2(c, 1); dup2(c, 2); }
		mount("proc", "/proc", "proc", 0, ""); mount("sysfs", "/sys", "sysfs", 0, "");
		int s = socket(AF_INET, SOCK_DGRAM, 0); struct ifreq i = {0}; strcpy(i.ifr_name, "lo"); i.ifr_flags = IFF_UP; ioctl(s, SIOCSIFFLAGS, &i); close(s); sleep(1);
	}
	setvbuf(stdout, NULL, _IONBF, 0);
	int m = open(ko, O_RDONLY); OK(m >= 0 && syscall(__NR_finit_module, m, "", 0) == 0, "module loads"); close(m);
	dev = open("/dev/pw5bpf", O_RDWR | O_CLOEXEC); OK(dev >= 0, "/dev/pw5bpf opens");
	OK(mount("bpf", "/sys/fs/bpf", "bpf", 0, "") == 0, "bpf filesystem mounts on /sys/fs/bpf");

	/* maps */
	__u32 k = 7, k2 = 0; __u64 v = 0x1122334455667788ULL, o = 0; int h = mk(BPF_MAP_TYPE_HASH, 4, 8, 16);
	OK(h >= 0 && el(BPF_MAP_UPDATE_ELEM, h, &k, &v, BPF_ANY) == 0 && el(BPF_MAP_LOOKUP_ELEM, h, &k, &o, 0) == 0 && o == v, "hash map write and read");
	{ union A a = {0}; a.a.map_fd = h; a.a.next_key = P(&k2); OK(bpf(BPF_MAP_GET_NEXT_KEY, &a) == 0 && k2 == 7, "first key with a NULL pointer"); }
	OK(el(BPF_MAP_DELETE_ELEM, h, &k, NULL, 0) == 0 && el(BPF_MAP_LOOKUP_ELEM, h, &k, &o, 0) < 0 && errno == ENOENT, "delete");
	int ar = mk(BPF_MAP_TYPE_ARRAY, 4, 8, 4); k = 3; o = 0; OK(ar >= 0 && el(BPF_MAP_UPDATE_ELEM, ar, &k, &v, 0) == 0 && el(BPF_MAP_LOOKUP_ELEM, ar, &k, &o, 0) == 0 && o == v, "array map");
	int filled = 0; for (__u32 i = 0; i < 20; i++) if (!el(BPF_MAP_UPDATE_ELEM, h, &i, &v, 0)) filled++; OK(filled == 16, "a full map refuses more: %d of 20", filled);
	OK(pin(h, "/sys/fs/bpf/t") == 0 && chmod("/sys/fs/bpf/t", 0644) == 0, "pin");
	int ro = get("/sys/fs/bpf/t", PW5_F_RDONLY); k = 1; OK(ro >= 0 && el(BPF_MAP_LOOKUP_ELEM, ro, &k, &o, 0) == 0 && el(BPF_MAP_UPDATE_ELEM, ro, &k, &v, 0) < 0 && errno == EPERM, "read-only open reads and cannot write");
	close(ro);

	/* the verifier must say no */
	struct bpf_insn bad1[] = { { .code = BPF_LDX | BPF_MEM | BPF_DW, .dst_reg = 0, .src_reg = 3 }, { .code = BPF_JMP | BPF_EXIT } };
	struct bpf_insn bad2[] = { { .code = BPF_JMP | BPF_JA, .off = -1 }, { .code = BPF_JMP | BPF_EXIT } };
	OK(load(BPF_PROG_TYPE_SOCKET_FILTER, bad1, 2) < 0 && load(BPF_PROG_TYPE_SOCKET_FILTER, bad2, 2) < 0, "verifier refuses a wild read and an endless loop");
	/* and so must the permission checks */
	pid_t c = fork(); int s; if (!c) { if (setuid(10050)) _exit(1); struct bpf_insn g[] = { { .code = BPF_ALU64 | BPF_MOV | BPF_K, .imm = 1 }, { .code = BPF_JMP | BPF_EXIT } };
		int r = get("/sys/fs/bpf/t", PW5_F_RDONLY); _exit(load(BPF_PROG_TYPE_SOCKET_FILTER, g, 2) < 0 && errno == EPERM && mk(1, 4, 4, 4) < 0 && errno == EPERM && get("/sys/fs/bpf/t", 0) < 0 && r >= 0 ? 0 : 1); }
	waitpid(c, &s, 0); OK(s == 0, "an app can read a shared map, but not load, create or write");

	/* Android's program */
	load_elf(obj);
	int cfg = mapfd("configuration_map"), app = mapfd("app_uid_stats_map"), own = mapfd("uid_owner_map"); __u8 z = 0; k = 1; el(BPF_MAP_UPDATE_ELEM, cfg, &k, &z, 0); k = 2; el(BPF_MAP_UPDATE_ELEM, cfg, &k, &z, 0);
	OK(attach(BPF_PROG_ATTACH, BPF_CGROUP_INET_INGRESS, prog_in) == 0 && attach(BPF_PROG_ATTACH, BPF_CGROUP_INET_EGRESS, prog_eg) == 0, "attach both directions");
	for (int f = 0; f < 2; f++) { struct stats x = {0}; __u32 u = 10123 + f; int r = traffic(u, f ? AF_INET6 : AF_INET); el(BPF_MAP_LOOKUP_ELEM, app, &u, &x, 0);
		printf("     uid %u: rx %llu packets %llu bytes, tx %llu packets %llu bytes\n", u, x.rxp, x.rxb, x.txp, x.txb);
		/* UDP: 5 x (100 + 28 or 48). TCP headers come on top. */
		OK(r == 0 && x.txb >= 5 * (f ? 148 : 128) + 1000 && x.rxb >= 5 * (f ? 148 : 128) + 1000, "IPv%d traffic counted for the app that made it (exit %d)", f ? 6 : 4, r); }
	/* rule "power saving": only listed apps may use the network */
	k = 1; z = 1 << 4; el(BPF_MAP_UPDATE_ELEM, cfg, &k, &z, 0); (void)own;
	OK(traffic(10200, AF_INET) == 0, "a blocking rule changes nothing while enforce is off");
	{ int e = open("/sys/module/bpf_pw5/parameters/enforce", O_WRONLY); OK(e >= 0 && write(e, "1", 1) == 1, "enforce on"); close(e); }
	int bl = traffic(10200, AF_INET); OK(bl == 7, "now the unlisted app is blocked (exit %d)", bl);
	OK(traffic(1000, AF_INET) == 0, "system traffic still passes");
	OK(attach(BPF_PROG_DETACH, BPF_CGROUP_INET_INGRESS, 0) == 0 && attach(BPF_PROG_DETACH, BPF_CGROUP_INET_EGRESS, 0) == 0, "detach");
	OK(traffic(10200, AF_INET) == 0, "the app is back online after detaching");

	OK(syscall(__NR_delete_module, "bpf_pw5", O_NONBLOCK) < 0, "module stays while it is in use");
	OK(umount("/sys/fs/bpf") == 0, "unmount"); for (int i = 3; i < 200; i++) close(i); sleep(1);
	OK(syscall(__NR_delete_module, "bpf_pw5", O_NONBLOCK) == 0, "module unloads");
	m = open(ko, O_RDONLY); OK(syscall(__NR_finit_module, m, "", 0) == 0 && syscall(__NR_delete_module, "bpf_pw5", O_NONBLOCK) == 0, "loads and unloads again");
	printf("RESULT %d passed, %d failed\n", passes, fails);
	if (init) { sync(); reboot(0x4321fedc); }
	return fails != 0;
}
