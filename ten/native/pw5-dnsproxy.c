/*
 * pw5-dnsproxy: answers Android 8.1's and 10's name lookups (/dev/socket/dnsproxyd, normally
 * served by netd) by asking the Kindle's own DNS servers over ordinary UDP sockets.
 * It never changes interfaces, routes or iptables.
 *
 * Usage: pw5-dnsproxy <socket> [ipconfig.txt to create]
 *        pw5-dnsproxy --lookup <host>          (test)
 */
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>

#define MAX_ADDRS 16
#define MAX_NS 4
/* bionic values */
#define B_EAI_AGAIN 2
#define B_EAI_FAIL 4
#define B_EAI_NODATA 7
#define B_EAI_NONAME 8

static int nameservers(struct in_addr *ns)
{
	/* The Kindle's live file, seen through init's root, so Wi-Fi changes are followed */
	static const char *files[] = { "/proc/1/root/var/run/resolv.conf", "/etc/resolv.conf" };
	int n = 0;
	for (size_t i = 0; i < 2 && n == 0; i++) {
		char line[256], ip[64];
		FILE *f = fopen(files[i], "re");
		if (!f) continue;
		while (n < MAX_NS && fgets(line, sizeof(line), f))
			if (sscanf(line, " nameserver %63s", ip) == 1 && inet_pton(AF_INET, ip, &ns[n]) == 1)
				n++;
		fclose(f);
	}
	return n;
}

static int skip_name(const uint8_t *p, int len, int o)
{
	while (o < len) {
		if (p[o] == 0) return o + 1;
		if ((p[o] & 0xC0) == 0xC0) return o + 2;
		o += p[o] + 1;
	}
	return -1;
}

/* A records only: Android sees an IPv4 network. Returns a bionic EAI_ code, 0 = found. */
static int parse(const uint8_t *r, int len, const uint8_t *q, int qlen, struct in_addr *out, int *count)
{
	if (len < qlen || memcmp(r, q, 2) || !(r[2] & 0x80) || memcmp(r + 12, q + 12, (size_t)qlen - 12))
		return -1;                       /* not the answer to this question */
	int rc = r[3] & 15, an = r[6] << 8 | r[7], o = qlen;
	if (rc == 3) return B_EAI_NODATA;
	if (rc != 0) return B_EAI_AGAIN;
	for (*count = 0; an-- > 0 && *count < MAX_ADDRS;) {
		o = skip_name(r, len, o);
		if (o < 0 || o + 10 > len) break;
		int type = r[o] << 8 | r[o + 1], cls = r[o + 2] << 8 | r[o + 3], rd = r[o + 8] << 8 | r[o + 9];
		o += 10;
		if (o + rd > len) break;
		if (type == 1 && cls == 1 && rd == 4) memcpy(&out[(*count)++], r + o, 4);
		o += rd;
	}
	return *count ? 0 : B_EAI_NODATA;
}

static int lookup(const char *host, struct in_addr *out, int *count)
{
	uint8_t q[512] = { 0 }, r[4096];
	struct in_addr ns[MAX_NS];
	int o = 12, n, result = B_EAI_AGAIN;

	*count = 1;
	if (inet_pton(AF_INET, host, out) == 1) return 0;
	if (!strcasecmp(host, "localhost")) { out->s_addr = htonl(INADDR_LOOPBACK); return 0; }
	if (strlen(host) > 253) return B_EAI_NONAME;

	int u = open("/dev/urandom", O_RDONLY | O_CLOEXEC);
	if (u < 0 || read(u, q, 2) != 2) return B_EAI_FAIL;
	close(u);
	q[2] = 1; q[5] = 1;                      /* recursion desired, one question */
	for (const char *p = host; *p;) {
		size_t l = strcspn(p, ".");
		if (l == 0 || l > 63) return B_EAI_NONAME;
		q[o++] = (uint8_t)l;
		memcpy(q + o, p, l);
		o += (int)l; p += l;
		if (*p == '.') p++;
	}
	o++;
	q[o + 1] = 1; q[o + 3] = 1; o += 4;      /* type A, class IN */

	n = nameservers(ns);
	for (int try = 0; try < 2 * n; try++) {
		struct sockaddr_in sa = { .sin_family = AF_INET, .sin_port = htons(53), .sin_addr = ns[try % n] };
		int fd = socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0);
		if (fd < 0) return B_EAI_FAIL;
		if (connect(fd, (struct sockaddr *)&sa, sizeof(sa)) == 0 && send(fd, q, (size_t)o, 0) == o) {
			struct pollfd pf = { fd, POLLIN, 0 };
			while (poll(&pf, 1, 2500) > 0) {
				ssize_t l = recv(fd, r, sizeof(r), 0);
				if (l < 0) break;
				int rc = parse(r, (int)l, q, o, out, count);
				if (rc < 0) continue;
				result = rc;
				if (rc != B_EAI_AGAIN) { close(fd); return rc; }
				break;
			}
		}
		close(fd);
	}
	return result;
}

/* Android 10's DnsResolver sends whole DNS questions. Pass one on; returns the answer's length or -errno. */
static int forward(const uint8_t *q, int qlen, uint8_t *r, int size)
{
	struct in_addr ns[MAX_NS];
	int n = nameservers(ns);
	for (int try = 0; try < 2 * n; try++) {
		struct sockaddr_in sa = { .sin_family = AF_INET, .sin_port = htons(53), .sin_addr = ns[try % n] };
		int fd = socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0), l = -1;
		if (fd < 0) return -errno;
		if (connect(fd, (struct sockaddr *)&sa, sizeof(sa)) == 0 && send(fd, q, (size_t)qlen, 0) == qlen) {
			struct pollfd pf = { fd, POLLIN, 0 };
			while (poll(&pf, 1, 2500) > 0) {
				l = (int)recv(fd, r, (size_t)size, 0);
				if (l < 0 || (l >= 12 && (r[2] & 0x80) && !memcmp(r, q, 2))) break;
				l = -1;                  /* not the answer to this question */
			}
		}
		close(fd);
		if (l >= 12) return l;
	}
	return -ETIMEDOUT;
}

static int unbase64(const char *s, uint8_t *out, int size)
{
	static const char tab[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
	uint32_t v = 0;
	int n = 0, bits = 0;
	for (; *s && *s != '='; s++) {
		const char *p = strchr(tab, *s);
		if (!p) return -1;
		v = v << 6 | (uint32_t)(p - tab);
		bits += 6;
		if (bits >= 8) {
			bits -= 8;
			if (n == size) return -1;
			out[n++] = (uint8_t)(v >> bits);
		}
	}
	return n;
}

static void put32(FILE *f, uint32_t v) { v = htonl(v); fwrite(&v, 4, 1, f); }
static void blob(FILE *f, const void *p, uint32_t n) { put32(f, n); if (n) fwrite(p, n, 1, f); }

static void serve(int c)
{
	char b[4200], *a[9] = { 0 }, *save = NULL;
	size_t n = 0;
	int argc = 0, count = 0;
	struct in_addr ip[MAX_ADDRS];
	alarm(30);
	while (n < sizeof(b)) {
		ssize_t k = read(c, b + n, 1);
		if (k <= 0) return;
		if (b[n] == '\0') break;
		n++;
	}
	if (n == sizeof(b)) return;
	for (char *t = strtok_r(b, " ", &save); t && argc < 9; t = strtok_r(NULL, " ", &save)) a[argc++] = t;
	FILE *f = fdopen(c, "w");
	if (!f || argc == 0) return;

	if (!strcmp(a[0], "getaddrinfo") && argc == 8) {
		/* host service flags family socktype protocol netid; "^" = none */
		int family = atoi(a[4]), type = atoi(a[5]), proto = atoi(a[6]);
		int port = !strcmp(a[2], "http") ? 80 : !strcmp(a[2], "https") ? 443 : atoi(a[2]);
		int rc = B_EAI_NODATA;
		if (!strcmp(a[1], "^")) { ip[0].s_addr = htonl(INADDR_LOOPBACK); count = 1; rc = 0; }
		else if (family != 10) rc = lookup(a[1], ip, &count);
		if (rc) { fwrite("401", 4, 1, f); rc = (int)htonl((uint32_t)rc); blob(f, &rc, 4); fclose(f); return; }
		fwrite("222", 4, 1, f);
		for (int i = 0; i < count; i++)
			for (int t = type > 0 ? type : 1; t <= (type > 0 ? type : 2); t++) {
				struct sockaddr_in sa = { .sin_family = AF_INET, .sin_port = htons((uint16_t)port), .sin_addr = ip[i] };
				/* Since Android 6 the struct is sent field by field, big-endian */
				put32(f, 1);             /* one more entry */
				put32(f, 0);             /* flags */
				put32(f, 2);             /* AF_INET */
				put32(f, (uint32_t)t);
				put32(f, proto > 0 ? (uint32_t)proto : t == 1 ? 6 : t == 2 ? 17 : 0);
				blob(f, &sa, sizeof(sa));
				blob(f, NULL, 0);
			}
		put32(f, 0);
	} else if (!strcmp(a[0], "gethostbyname") && argc == 4) {
		int rc = atoi(a[3]) == 10 ? B_EAI_NODATA : lookup(a[2], ip, &count);
		if (rc) { fwrite("401", 4, 1, f); put32(f, 0); fclose(f); return; }
		fwrite("222", 4, 1, f);
		blob(f, a[2], (uint32_t)strlen(a[2]) + 1);
		put32(f, 0);                             /* no aliases */
		put32(f, 2);
		put32(f, 4);
		for (int i = 0; i < count; i++) {
			uint8_t pad[16] = { 0 };
			memcpy(pad, &ip[i], 4);
			blob(f, pad, 16);
		}
		put32(f, 0);
	} else if (!strcmp(a[0], "resnsend") && argc == 4) {
		/* netid flags question; answer: result code (or -errno), length, bytes */
		uint8_t q[3200], r[4096];
		int l = unbase64(a[3], q, sizeof(q));
		l = l < 12 ? -EINVAL : forward(q, l, r, sizeof(r));
		put32(f, l < 0 ? (uint32_t)l : r[3] & 15u);
		if (l >= 0) blob(f, r, (uint32_t)l);
	} else {
		fwrite("401", 4, 1, f);
		put32(f, 0);
	}
	fclose(f);
}

static void utf(FILE *f, const char *s)
{
	uint16_t n = htons((uint16_t)strlen(s));
	fwrite(&n, 2, 1, f);
	fputs(s, f);
}

/* Static address for the pretend card (IpConfigStore format 2). Display only: nothing applies it. */
static void write_ipconfig(const char *path)
{
	FILE *f = fopen(path, "we");
	if (!f) { perror(path); return; }
	put32(f, 2);
	utf(f, "ipAssignment"); utf(f, "STATIC");
	utf(f, "linkAddress"); utf(f, "10.0.2.15"); put32(f, 24);
	utf(f, "gateway"); put32(f, 0); put32(f, 1); utf(f, "10.0.2.2");
	utf(f, "dns"); utf(f, "10.0.2.3");
	utf(f, "proxySettings"); utf(f, "NONE");
	utf(f, "id"); put32(f, 0);
	utf(f, "eos");
	fclose(f);
	if (chown(path, 1000, 1000) < 0) perror("chown");
}

int main(int argc, char **argv)
{
	if (argc == 3 && !strcmp(argv[1], "--lookup")) {
		struct in_addr ip[MAX_ADDRS];
		int n = 0, rc = lookup(argv[2], ip, &n);
		for (int i = 0; !rc && i < n; i++) puts(inet_ntoa(ip[i]));
		if (rc) printf("error %d\n", rc);
		return rc;
	}
	if (argc < 2) { fprintf(stderr, "Usage: %s <socket> [ipconfig]\n", argv[0]); return 1; }
	struct sockaddr_un sa = { .sun_family = AF_UNIX };
	if (strlen(argv[1]) >= sizeof(sa.sun_path)) return 1;
	strcpy(sa.sun_path, argv[1]);
	if (argc > 2) write_ipconfig(argv[2]);
	signal(SIGCHLD, SIG_IGN);
	unlink(argv[1]);
	int l = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
	if (l < 0 || bind(l, (struct sockaddr *)&sa, sizeof(sa)) || chmod(argv[1], 0666) || listen(l, 32)) {
		perror("pw5-dnsproxy");
		return 1;
	}
	for (;;) {
		int c = accept(l, NULL, NULL);
		if (c < 0) { if (errno != EINTR) usleep(100000); continue; }
		pid_t p = fork();
		if (p == 0) { close(l); serve(c); _exit(0); }
		close(c);
	}
}
