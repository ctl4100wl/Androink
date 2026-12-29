/* Only program of a QEMU machine: loads ion_pw5.ko and uses /dev/ion the way Android's libion does */
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/mount.h>
#include <sys/reboot.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/sysmacros.h>
#include <sys/wait.h>
#include <unistd.h>
#include <linux/types.h>
#include "../uapi/ion.h"
#include "../uapi/dma-buf.h"

static int ok, bad;
#define T(c, ...) do { if (c) { ok++; printf("ok   "); } else { bad++; printf("FAIL (%s) ", strerror(errno)); } printf(__VA_ARGS__); printf("\n"); } while (0)

static long mem(const char *k)
{
	char l[128]; long v = -1; FILE *f = fopen("/proc/meminfo", "r");
	while (fgets(l, sizeof(l), f)) if (!strncmp(l, k, strlen(k))) v = atol(l + strlen(k) + 1);
	fclose(f); return v;
}

static int ion;
static int share(size_t len, unsigned flags, ion_user_handle_t *h)
{
	struct ion_allocation_data a = { .len = len, .align = 0, .heap_id_mask = ~0u, .flags = flags };
	if (ioctl(ion, ION_IOC_ALLOC, &a)) return -1;
	struct ion_fd_data s = { .handle = a.handle };
	if (ioctl(ion, ION_IOC_SHARE, &s)) return -1;
	*h = a.handle; return s.fd;
}
static int drop(ion_user_handle_t h) { struct ion_handle_data d = { .handle = h }; return ioctl(ion, ION_IOC_FREE, &d); }

static void one(size_t len, unsigned flags, const char *name)
{
	ion_user_handle_t h; int fd = share(len, flags, &h);
	T(fd >= 0, "%s: allocate and share %zu KB", name, len >> 10);
	if (fd < 0) return;
	unsigned *p = mmap(NULL, len, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
	T(p != MAP_FAILED, "%s: map", name);
	if (p == MAP_FAILED) return;
	size_t n = len / 4, i, dirty = 0;
	for (i = 0; i < n; i++) dirty += p[i] != 0;
	T(dirty == 0, "%s: memory is handed out zeroed", name);
	struct dma_buf_sync b = { .flags = DMA_BUF_SYNC_START | DMA_BUF_SYNC_RW };
	T(!ioctl(fd, DMA_BUF_IOCTL_SYNC, &b), "%s: begin CPU access", name);
	for (i = 0; i < n; i++) p[i] = i * 2654435761u;
	b.flags = DMA_BUF_SYNC_END | DMA_BUF_SYNC_RW;
	T(!ioctl(fd, DMA_BUF_IOCTL_SYNC, &b), "%s: end CPU access", name);
	struct ion_fd_data s = { .fd = fd };
	T(!ioctl(ion, ION_IOC_SYNC, &s), "%s: old style sync", name);
	pid_t c = fork();
	if (!c) {	/* another process, as mediaserver and the codec service are */
		int me = open("/dev/ion", O_RDONLY); struct ion_fd_data im = { .fd = fd };
		if (me < 0 || ioctl(me, ION_IOC_IMPORT, &im)) _exit(1);
		unsigned *q = mmap(NULL, len, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
		if (q == MAP_FAILED) _exit(2);
		for (size_t k = 0; k < n; k++) if (q[k] != k * 2654435761u) _exit(3);
		q[n - 1] = 42; _exit(0);
	}
	int st; waitpid(c, &st, 0);
	T(WIFEXITED(st) && !WEXITSTATUS(st) && p[n - 1] == 42, "%s: second process imports, reads and writes it (%x)", name, st);
	T(!drop(h), "%s: free the handle", name);
	T(p[0] == 0 && p[1] == 2654435761u, "%s: still there while it is mapped", name);
	munmap(p, len); close(fd);
}

int main(void)
{
	setvbuf(stdout, NULL, _IONBF, 0);
	mkdir("/proc", 0755); mount("p", "/proc", "proc", 0, "");
	int m = open("/ion_pw5.ko", O_RDONLY);
	T(!syscall(__NR_finit_module, m, "", 0), "load the module");
	char l[128], n[64]; int mi = -1, x; FILE *f = fopen("/proc/misc", "r");
	while (fgets(l, sizeof(l), f)) if (sscanf(l, "%d %63s", &x, n) == 2 && !strcmp(n, "ion")) mi = x;
	fclose(f); mknod("/dev/ion", S_IFCHR | 0666, makedev(10, mi));
	ion = open("/dev/ion", O_RDONLY); T(ion >= 0, "open /dev/ion");
	errno = 0; T(drop(0) == -1 && errno == EINVAL, "libion sees the old interface (EINVAL)");
	struct ion_allocation_data z = { .len = 0, .heap_id_mask = ~0u };
	T(ioctl(ion, ION_IOC_ALLOC, &z) == -1, "refuses size 0");
	struct ion_allocation_data w = { .len = 4096, .heap_id_mask = 1u << 20 };
	T(ioctl(ion, ION_IOC_ALLOC, &w) == -1, "refuses a heap that does not exist");
	one(4096, 0, "uncached"); one(3 << 20, 0, "uncached");
	one(4096, ION_FLAG_CACHED, "cached"); one(3 << 20, ION_FLAG_CACHED, "cached");
	one((3 << 20) + 4096, ION_FLAG_CACHED | ION_FLAG_CACHED_NEEDS_SYNC, "needs-sync");
	long a = mem("MemAvailable"); int e = 0;
	for (int i = 0; i < 300; i++) { ion_user_handle_t h; int fd = share(2 << 20, i & 1 ? ION_FLAG_CACHED : 0, &h); if (fd < 0) { e++; continue; } e += !!drop(h); close(fd); }
	int d = open("/proc/sys/vm/drop_caches", O_WRONLY); write(d, "3", 1); usleep(300000);
	long b = mem("MemAvailable");
	T(!e && a - b < 12000, "600 MB allocated and freed in turns, %ld KB not returned", a - b);
	/* a program that dies with buffers open */
	a = mem("MemAvailable");
	pid_t c = fork(); if (!c) { ion = open("/dev/ion", O_RDONLY); ion_user_handle_t h; for (int i = 0; i < 20; i++) share(2 << 20, 0, &h); kill(getpid(), 9); }
	waitpid(c, NULL, 0); write(d, "3", 1); usleep(300000); b = mem("MemAvailable");
	T(a - b < 12000, "40 MB of a killed program is returned, %ld KB missing", a - b);
	printf("RESULT %d passed, %d failed\n", ok, bad); sync(); reboot(0x4321fedc); return 0;
}
