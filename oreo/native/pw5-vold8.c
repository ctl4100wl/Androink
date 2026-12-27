/*
 * pw5-vold8: stands in for Android 8.1's vold. It mounts and formats nothing: it only tells the
 * framework that the built-in shared storage exists (the sdcard daemon serves the files), and
 * answers "OK" to everything else.
 *
 * Usage: pw5-vold8 <vold socket> <cryptd socket>
 */
#include <errno.h>
#include <poll.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

#define MAX_CLIENTS 8
struct client { int fd; size_t len; char buf[8192]; } clients[MAX_CLIENTS];

static int say(int fd, const char *fmt, ...)
{
	char m[256];
	va_list ap;
	va_start(ap, fmt);
	int n = vsnprintf(m, sizeof(m), fmt, ap);
	va_end(ap);
	if (n < 0 || (size_t)n >= sizeof(m)) return -1;
	size_t off = 0, len = (size_t)n + 1;	/* messages end with NUL */
	while (off < len) {
		ssize_t w = write(fd, m + off, len - off);
		if (w < 0 && errno == EINTR) continue;
		if (w <= 0) return -1;
		off += (size_t)w;
	}
	return 0;
}

static int command(int fd, char *line)
{
	char *end;
	unsigned long seq = strtoul(line, &end, 10);
	while (*end == ' ') end++;

	if (!strcmp(end, "volume reset")) {
		/* created: type 2 = emulated, no disk, no partition; state 0 = unmounted */
		if (say(fd, "650 emulated 2 \"\" \"\"") || say(fd, "651 emulated 0")) return -1;
	} else if (!strncmp(end, "volume mount emulated ", 22)) {
		if (say(fd, "651 emulated 1") || say(fd, "656 emulated /data/media") ||
		    say(fd, "655 emulated /storage/emulated") || say(fd, "651 emulated 2")) return -1;
	} else if (!strcmp(end, "volume unmount emulated")) {
		if (say(fd, "651 emulated 5") || say(fd, "651 emulated 0")) return -1;
	} else if (!strcmp(end, "cryptfs getpwtype")) {
		return say(fd, "213 %lu default", seq);
	} else if (!strcmp(end, "cryptfs isConvertibleToFBE")) {
		return say(fd, "200 %lu 0", seq);
	} else if (!strcmp(end, "cryptfs cryptocomplete")) {
		return say(fd, "200 %lu -1", seq);
	} else if (!strncmp(end, "volume format", 13) || !strncmp(end, "volume partition", 16) ||
		   !strncmp(end, "volume move_storage", 19) || !strncmp(end, "cryptfs enablecrypto", 20) ||
		   !strncmp(end, "asec create", 11) || !strncmp(end, "obb mount", 9)) {
		return say(fd, "400 %lu Not available on the Kindle", seq);
	}
	return say(fd, "200 %lu OK", seq);
}

static int listen_on(const char *path)
{
	struct sockaddr_un a = { .sun_family = AF_UNIX };
	if (strlen(path) >= sizeof(a.sun_path)) return -1;
	strcpy(a.sun_path, path);
	unlink(path);
	int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
	if (fd < 0 || bind(fd, (struct sockaddr *)&a, sizeof(a)) || listen(fd, 4)) return -1;
	/* only the system server (uid 1000) may talk to it */
	if (chown(path, 0, 1000) || chmod(path, 0660)) perror(path);
	return fd;
}

int main(int argc, char **argv)
{
	struct pollfd p[MAX_CLIENTS + 2];
	if (argc != 3) { fprintf(stderr, "Usage: %s <vold socket> <cryptd socket>\n", argv[0]); return 1; }
	signal(SIGPIPE, SIG_IGN);
	for (int i = 0; i < 2; i++) {
		p[i].fd = listen_on(argv[i + 1]);
		p[i].events = POLLIN;
		if (p[i].fd < 0) { perror(argv[i + 1]); return 1; }
	}
	for (int i = 0; i < MAX_CLIENTS; i++) clients[i].fd = -1;
	for (;;) {
		for (int i = 0; i < MAX_CLIENTS; i++) { p[i + 2].fd = clients[i].fd; p[i + 2].events = POLLIN; p[i + 2].revents = 0; }
		if (poll(p, MAX_CLIENTS + 2, -1) < 0) { if (errno == EINTR) continue; return 1; }
		for (int i = 0; i < MAX_CLIENTS; i++) {
			struct client *c = &clients[i];
			if (c->fd < 0 || !p[i + 2].revents) continue;
			ssize_t n = read(c->fd, c->buf + c->len, sizeof(c->buf) - c->len);
			int bad = n <= 0;
			if (!bad) {
				c->len += (size_t)n;
				char *s = c->buf, *z;
				while (!bad && (z = memchr(s, 0, c->len - (size_t)(s - c->buf)))) { bad = command(c->fd, s) < 0; s = z + 1; }
				c->len -= (size_t)(s - c->buf);
				memmove(c->buf, s, c->len);
				if (c->len == sizeof(c->buf)) bad = 1;
			}
			if (bad) { close(c->fd); c->fd = -1; c->len = 0; }
		}
		for (int i = 0; i < 2; i++) {
			if (!(p[i].revents & POLLIN)) continue;
			int fd = accept(p[i].fd, NULL, NULL), j;
			for (j = 0; fd >= 0 && j < MAX_CLIENTS; j++) if (clients[j].fd < 0) { clients[j].fd = fd; clients[j].len = 0; break; }
			if (fd >= 0 && j == MAX_CLIENTS) close(fd);
		}
	}
}
