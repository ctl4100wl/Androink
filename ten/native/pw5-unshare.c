/* pw5-unshare PROGRAM ARGS...: run a program in its own mount namespace.
 *
 * Zygote does this by itself, but only after it has opened its files. In a chroot the paths of
 * those files then show up as "/<chroot folder>/system/..." and zygote refuses to go on. Done
 * here first, every path stays right. PW5_MOUNT_NS tells zygote that it is already done.
 *
 * Zygote also refuses to go on with files open that it does not know, so whatever the caller left
 * open is closed, except its own two sockets (ANDROID_SOCKET_zygote, ..._usap_pool_primary).
 */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <sched.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mount.h>
#include <unistd.h>

int main(int argc, char **argv)
{
	if (argc < 2) return 2;
	/* never go on in the shared namespace: zygote unmounts things */
	if (unshare(CLONE_NEWNS)) { fprintf(stderr, "pw5-unshare: %s\n", strerror(errno)); return 1; }
	if (mount("rootfs", "/", NULL, MS_SLAVE | MS_REC, NULL)) { fprintf(stderr, "pw5-unshare: slave: %s\n", strerror(errno)); return 1; }
	const char *s = getenv("ANDROID_SOCKET_zygote"), *u = getenv("ANDROID_SOCKET_usap_pool_primary");
	int keep = s ? atoi(s) : -1, keep2 = u ? atoi(u) : -1;
	for (int fd = 3; fd < 1024; fd++) if (fd != keep && fd != keep2) close(fd);
	/* these were opened before the switch as well; zygote only accepts /dev/null here */
	int n = open("/dev/null", O_RDWR);
	if (n < 0) return 1;
	for (int fd = 0; fd < 3; fd++) dup2(n, fd);
	if (n > 2) close(n);
	setenv("PW5_MOUNT_NS", "1", 1);
	execv(argv[1], argv + 1);
	return 1;
}
