/*
 * pw5-run: start an Android daemon as its own user, as Android's init would, without init.
 *
 * Usage: pw5-run <uid> <gid> <group,group,...|-> <program> [args...]
 */
#include <errno.h>
#include <grp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <unistd.h>

int main(int argc, char **argv)
{
	gid_t groups[32];
	size_t n = 0;

	if (argc < 5) {
		fprintf(stderr, "Usage: %s <uid> <gid> <groups|-> <program> [args...]\n", argv[0]);
		return 1;
	}
	uid_t uid = (uid_t)atoi(argv[1]);
	gid_t gid = (gid_t)atoi(argv[2]);
	if (strcmp(argv[3], "-"))
		for (char *g = strtok(argv[3], ","); g && n < 32; g = strtok(NULL, ","))
			groups[n++] = (gid_t)atoi(g);

	struct rlimit rl = { 40, 40 };	/* "setrlimit 13 40 40" in init.rc */
	setrlimit(RLIMIT_NICE, &rl);

	if (setgroups(n, groups) || setgid(gid) || setuid(uid)) {
		fprintf(stderr, "pw5-run: %s: cannot become %d:%d: %s\n", argv[4], uid, gid, strerror(errno));
		return 1;
	}
	execv(argv[4], &argv[4]);
	fprintf(stderr, "pw5-run: %s: %s\n", argv[4], strerror(errno));
	return 1;
}
