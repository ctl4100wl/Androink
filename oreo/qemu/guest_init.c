/*
 * First process of the QEMU test machine. Repeats what start_android.sh does on the Kindle
 * (same modules, same private /dev), then starts the image's chroot init. A root shell inside the
 * chroot is on the second serial port. Test only.
 */
#include <errno.h>
#include <fcntl.h>
#include <net/if.h>
#include <net/route.h>
#include <arpa/inet.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mount.h>
#include <sys/reboot.h>
#include <sys/stat.h>
#include <sys/swap.h>
#include <sys/syscall.h>
#include <sys/sysmacros.h>
#include <sys/wait.h>
#include <termios.h>
#include <unistd.h>

#define R "/android"
static void die(const char *m) { printf("GUEST FAIL %s: %s\n", m, strerror(errno)); fflush(stdout); sleep(2); sync(); reboot(0x4321fedc); }

static void mnt(const char *s, const char *d, const char *t, unsigned long f, const char *o) { mkdir(d, 0755); if (mount(s, d, t, f, o)) die(d); }
static void node(const char *p, int ma, int mi) { unlink(p); if (mknod(p, S_IFCHR | 0666, makedev(ma, mi))) die(p); chmod(p, 0666); }
static int misc(const char *name)
{
	char l[128], n[64]; int m, r = -1; FILE *f = fopen("/proc/misc", "r");
	while (f && fgets(l, sizeof(l), f)) if (sscanf(l, "%d %63s", &m, n) == 2 && !strcmp(n, name)) r = m;
	if (f) fclose(f);
	if (r < 0) { errno = ENOENT; die(name); }
	return r;
}
static void insmod(const char *p, const char *args) { int fd = open(p, O_RDONLY); if (fd < 0 || syscall(__NR_finit_module, fd, args, 0)) die(p); close(fd); }
static void put(const char *p, const char *v) { int fd = open(p, O_WRONLY); if (fd < 0 || write(fd, v, strlen(v)) < 0) printf("GUEST warn %s\n", p); if (fd >= 0) close(fd); }

static void net_up(void)
{
	int s = socket(AF_INET, SOCK_DGRAM, 0);
	struct ifreq i; struct sockaddr_in *a = (void *)&i.ifr_addr; struct rtentry rt;
	memset(&i, 0, sizeof(i)); strcpy(i.ifr_name, "lo"); i.ifr_flags = IFF_UP; ioctl(s, SIOCSIFFLAGS, &i);
	/* named like the Kindle's */
	memset(&i, 0, sizeof(i)); strcpy(i.ifr_name, "eth0"); strcpy(i.ifr_newname, "wlan0"); ioctl(s, SIOCSIFNAME, &i);
	memset(&i, 0, sizeof(i)); strcpy(i.ifr_name, "wlan0");
	a->sin_family = AF_INET; inet_aton("10.0.2.15", &a->sin_addr); ioctl(s, SIOCSIFADDR, &i);
	inet_aton("255.255.255.0", &a->sin_addr); ioctl(s, SIOCSIFNETMASK, &i);
	i.ifr_flags = IFF_UP | IFF_RUNNING; if (ioctl(s, SIOCSIFFLAGS, &i)) printf("GUEST warn no network\n");
	memset(&rt, 0, sizeof(rt));
	((struct sockaddr_in *)&rt.rt_dst)->sin_family = AF_INET; ((struct sockaddr_in *)&rt.rt_genmask)->sin_family = AF_INET;
	((struct sockaddr_in *)&rt.rt_gateway)->sin_family = AF_INET; inet_aton("10.0.2.2", &((struct sockaddr_in *)&rt.rt_gateway)->sin_addr);
	rt.rt_flags = RTF_UP | RTF_GATEWAY; ioctl(s, SIOCADDRT, &rt); close(s);
}

int main(void)
{
	mkdir("/proc", 0755); mkdir("/sys", 0755); mkdir("/dev", 0755);
	mount("devtmpfs", "/dev", "devtmpfs", 0, "");
	int c = open("/dev/console", O_RDWR); if (c >= 0) { dup2(c, 0); dup2(c, 1); dup2(c, 2); }
	setvbuf(stdout, NULL, _IONBF, 0);
	mnt("proc", "/proc", "proc", 0, ""); mnt("sysfs", "/sys", "sysfs", 0, "");
	put("/sys/block/zram0/disksize", "1073741824");
	{	/* mkswap */
		int fd = open("/dev/zram0", O_RDWR); char pg[4096] = { 0 }; unsigned *h = (void *)(pg + 1024);
		h[0] = 1; h[1] = 1073741824u / 4096 - 1; memcpy(pg + 4086, "SWAPSPACE2", 10);
		if (fd < 0 || write(fd, pg, 4096) != 4096) printf("GUEST warn zram\n");
		close(fd); if (swapon("/dev/zram0", 0)) printf("GUEST warn swapon\n");
	}
	insmod("/ashmem_linux.ko", ""); insmod("/vfb_pw5.ko", "xres=1236 yres=1648 bpp=32");
	net_up();
	mnt("/dev/vda", R, "ext4", MS_NOATIME, "");
	mnt("proc", R "/proc", "proc", 0, ""); mnt("sysfs", R "/sys", "sysfs", MS_RDONLY, "");
	mnt("tmpfs", R "/dev", "tmpfs", 0, "mode=0755");
	mount("/dev/null", R "/proc/sysrq-trigger", NULL, MS_BIND, NULL);
	const char *d[] = { "pts", "shm", "socket", "graphics", "input", "block" };
	for (int i = 0; i < 6; i++) { char p[64]; snprintf(p, sizeof(p), R "/dev/%s", d[i]); mkdir(p, 0755); }
	mount("devpts", R "/dev/pts", "devpts", 0, ""); chmod(R "/dev/socket", 01777);
	node(R "/dev/null", 1, 3); node(R "/dev/zero", 1, 5); node(R "/dev/full", 1, 7); node(R "/dev/random", 1, 8);
	node(R "/dev/urandom", 1, 9); node(R "/dev/kmsg", 1, 11); node(R "/dev/tty", 5, 0); node(R "/dev/ptmx", 5, 2);
	node(R "/dev/ashmem", 10, misc("ashmem")); node(R "/dev/binder", 10, misc("vndbinder"));
	node(R "/dev/vndbinder", 10, misc("vndbinder")); node(R "/dev/hwbinder", 10, misc("hwbinder")); node(R "/dev/fuse", 10, 229);
	struct stat st; int fbminor = stat("/dev/fb1", &st) == 0 ? 1 : 0;
	node(R "/dev/graphics/fb0", 29, fbminor); printf("GUEST framebuffer minor %d\n", fbminor);
	for (int i = 0; i < 4; i++) { char a[64], b[64]; snprintf(a, sizeof(a), "/dev/input/event%d", i); snprintf(b, sizeof(b), R "/dev/input/event%d", i); if (stat(a, &st) == 0) node(b, major(st.st_rdev), minor(st.st_rdev)); }
	if (stat("/dev/vdb", &st) == 0) { mknod(R "/dev/block/vdb", S_IFBLK | 0600, st.st_rdev); }
	{ FILE *f = fopen(R "/system/etc/resolv.conf", "w"); if (f) { fputs("nameserver 10.0.2.3\n", f); fclose(f); } }
	{ FILE *f = fopen(R "/data/.timezone", "w"); if (f) { fputs("Etc/UTC\n", f); fclose(f); } }
	if (chroot(R) || chdir("/")) die("chroot");
	printf("GUEST entering chroot\n");
	pid_t a = fork();
	if (a == 0) {
		setsid(); setenv("ANDROID_NONINTERACTIVE", "1", 1);
		int n = open("/dev/null", O_RDONLY); dup2(n, 0);
		execl("/sbin/android-chroot-init.sh", "/sbin/android-chroot-init.sh", NULL); die("exec init");
	}
	if (getenv("pw5dbg") && fork() == 0) for (;;) {	/* pw5dbg=1 on the kernel command line: what is everything waiting for? */
		sleep(20); printf("GUEST ---- processes\n");
		for (int i = 2; i < 2000; i++) {
			const char *w[] = { "cmdline", "wchan", "syscall" }; char p[64], b[200];
			int first = 1;
			for (int k = 0; k < 3; k++) {
				snprintf(p, sizeof(p), "/proc/%d/%s", i, w[k]); int fd = open(p, O_RDONLY); if (fd < 0) break;
				int n = read(fd, b, 120); close(fd); if (n <= 0) { if (k == 0) break; n = 0; }
				for (int j = 0; j < n; j++) if (b[j] == 0 || b[j] == '\n') b[j] = ' ';
				b[n] = 0; if (first) { printf("GUEST %d ", i); first = 0; } printf("%s | ", b);
			}
			if (!first) printf("\n");
		}
		int fd = open("/data/boot.log", O_RDONLY); char b[1500]; if (fd >= 0) { off_t e = lseek(fd, 0, SEEK_END); lseek(fd, e > 1400 ? e - 1400 : 0, SEEK_SET); int n = read(fd, b, 1400); if (n > 0) { b[n] = 0; printf("%s\n", b); } close(fd); }
	}
	mknod("/dev/hvc0", S_IFCHR | 0600, makedev(229, 0));
	pid_t sh = 0;
	for (;;) {
		if (!sh && (sh = fork()) == 0) {
			setsid(); int t = open("/dev/hvc0", O_RDWR);
			if (t < 0) _exit(1);
			struct termios tio; tcgetattr(t, &tio); cfmakeraw(&tio); tcsetattr(t, TCSANOW, &tio);
			dup2(t, 0); dup2(t, 1); dup2(t, 2);
			execl("/system/bin/sh", "sh", "-c", ". /system/etc/pw5-env.sh; exec sh", NULL); _exit(1);
		}
		int s; pid_t p = wait(&s);
		if (p == a) { printf("GUEST android init ended: %d\n", WIFEXITED(s) ? WEXITSTATUS(s) : -WTERMSIG(s)); a = -2; }
		if (p == sh) { sh = 0; sleep(1); }
	}
}
