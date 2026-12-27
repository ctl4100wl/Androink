/*
 * pw5-sock-exec: Bind an AF_UNIX SOCK_STREAM socket, export ANDROID_SOCKET_<name>=<fd>
 * (with CLOEXEC cleared), and execv() an Android daemon — matching what Android init
 * provides for zygote, installd, etc., with zero /init and zero SELinux/reboot().
 *
 * Usage: pw5-sock-exec <name> <sock_path> <octal_mode> <program> [args...]
 */
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

int main(int argc, char **argv)
{
	if (argc < 5) {
		fprintf(stderr, "Usage: %s <name> <sock_path> <octal_mode> <program> [args...]\n", argv[0]);
		return 1;
	}

	const char *name = argv[1];
	const char *path = argv[2];
	mode_t mode = (mode_t)strtoul(argv[3], NULL, 8);

	unlink(path);
	/* init.rc declares lmkd's socket as seqpacket; all others are streams */
	int fd = socket(AF_UNIX, strcmp(name, "lmkd") ? SOCK_STREAM : SOCK_SEQPACKET, 0);
	if (fd < 0) {
		fprintf(stderr, "pw5-sock-exec: socket: %s\n", strerror(errno));
		return 1;
	}

	struct sockaddr_un addr;
	memset(&addr, 0, sizeof(addr));
	addr.sun_family = AF_UNIX;
	strncpy(addr.sun_path, path, sizeof(addr.sun_path) - 1);

	if (bind(fd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
		fprintf(stderr, "pw5-sock-exec: bind(%s): %s\n", path, strerror(errno));
		return 1;
	}
	chmod(path, mode);
	if (listen(fd, 16) < 0) {
		fprintf(stderr, "pw5-sock-exec: listen(%s): %s\n", path, strerror(errno));
		return 1;
	}

	/* Ensure fd is inherited across execv */
	int flags = fcntl(fd, F_GETFD);
	if (flags >= 0)
		fcntl(fd, F_SETFD, flags & ~FD_CLOEXEC);

	char env_key[128];
	char env_val[32];
	snprintf(env_key, sizeof(env_key), "ANDROID_SOCKET_%s", name);
	snprintf(env_val, sizeof(env_val), "%d", fd);
	setenv(env_key, env_val, 1);

	/* Same as "setrlimit 13 40 40" in init.rc: apps may restore normal thread priority */
	struct rlimit rl = { 40, 40 };
	if (setrlimit(RLIMIT_NICE, &rl) < 0)
		fprintf(stderr, "pw5-sock-exec: setrlimit(NICE): %s\n", strerror(errno));

	execv(argv[4], &argv[4]);
	fprintf(stderr, "pw5-sock-exec: execv(%s): %s\n", argv[4], strerror(errno));
	return 1;
}
