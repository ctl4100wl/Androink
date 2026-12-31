/*
 * pw5-prop-init: property area + /dev/socket/property_service for Android 10 in a chroot.
 * Stands in for the property half of Android's init, without anything that can touch the Kindle:
 * no SELinux, no services, no mounts and no reboot(). A power-off or restart asked for by Android
 * (sys.powerctl) only creates /data/.pw5-powerctl, and the chroot init then returns to the Kindle.
 *
 * /dev/__properties__ is a plain file: bionic then uses its single-area layout.
 */

#define _GNU_SOURCE
#include <ctype.h>
#include <dirent.h>
#include <limits.h>
#include <linux/futex.h>
#include <sys/syscall.h>
#include <sys/time.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

#define PROP_AREA_MAGIC      0x504f5250U
#define PROP_AREA_VERSION    0xfc6ed0abU
#define PA_SIZE              (256U * 1024U)
#define PA_HEADER_SIZE       128U
#define PA_DATA_SIZE         (PA_SIZE - PA_HEADER_SIZE)

#define PROP_NAME_MAX        32
#define PROP_VALUE_MAX       92
#define PROP_LONG_NAME_MAX   256
#define PROP_MSG_SETPROP     1
#define PROP_MSG_SETPROP2    0x00020001U
#define PROP_ERROR           0x0008

#ifndef BIONIC_ALIGN
#define BIONIC_ALIGN(x, a)   (((x) + ((a) - 1U)) & ~((a) - 1U))
#endif

struct prop_area {
	uint32_t bytes_used;
	volatile uint32_t serial;
	uint32_t magic;
	uint32_t version;
	uint32_t reserved[28];
	char data[0];
};

struct prop_bt {
	uint8_t namelen;
	uint8_t reserved[3];
	volatile uint32_t prop;
	volatile uint32_t left;
	volatile uint32_t right;
	volatile uint32_t children;
	char name[0];
};

struct prop_info {
	volatile uint32_t serial;
	char value[PROP_VALUE_MAX];
	char name[0];
};

struct prop_msg {
	uint32_t cmd;
	char name[PROP_NAME_MAX];
	char value[PROP_VALUE_MAX];
};

static struct prop_area *g_pa = NULL;
static volatile sig_atomic_t g_running = 1;

static void handle_sig(int sig)
{
	(void)sig;
	g_running = 0;
}

static inline void *to_prop_obj(uint32_t off)
{
	if (off == 0 || off > PA_DATA_SIZE)
		return NULL;
	return g_pa->data + off;
}

static inline uint32_t to_prop_off(const void *obj)
{
	return (uint32_t)((const char *)obj - g_pa->data);
}

static void *allocate_obj(size_t size, uint32_t *off_out)
{
	uint32_t aligned = BIONIC_ALIGN((uint32_t)size, sizeof(uint32_t));
	if (g_pa->bytes_used + aligned > PA_DATA_SIZE)
		return NULL;
	uint32_t off = g_pa->bytes_used;
	g_pa->bytes_used += aligned;
	if (off_out)
		*off_out = off;
	return g_pa->data + off;
}

static int cmp_prop_name(const char *one, uint8_t one_len, const char *two, uint8_t two_len)
{
	if (one_len < two_len)
		return -1;
	if (one_len > two_len)
		return 1;
	return memcmp(one, two, one_len);
}

static struct prop_bt *root_node(void)
{
	return (struct prop_bt *)g_pa->data;
}

static struct prop_bt *new_prop_bt(const char *name, uint8_t namelen, uint32_t *off_out)
{
	size_t sz = sizeof(struct prop_bt) + (size_t)namelen + 1;
	struct prop_bt *bt = allocate_obj(sz, off_out);
	if (!bt)
		return NULL;
	memset(bt, 0, sz);
	bt->namelen = namelen;
	memcpy(bt->name, name, namelen);
	bt->name[namelen] = '\0';
	return bt;
}

static struct prop_info *new_prop_info(const char *name, uint8_t namelen,
                                       const char *value, uint8_t valuelen, uint32_t *off_out)
{
	size_t sz = sizeof(struct prop_info) + (size_t)namelen + 1;
	struct prop_info *pi = allocate_obj(sz, off_out);
	if (!pi)
		return NULL;
	memset(pi, 0, sz);
	memcpy(pi->name, name, namelen);
	pi->name[namelen] = '\0';
	memcpy(pi->value, value, valuelen);
	pi->value[valuelen] = '\0';
	pi->serial = ((uint32_t)valuelen << 24);
	return pi;
}

static struct prop_bt *find_prop_bt(struct prop_bt *bt, const char *name, uint8_t namelen, int alloc_if_needed)
{
	struct prop_bt *current = bt;
	while (1) {
		if (!current)
			return NULL;
		int ret = cmp_prop_name(name, namelen, current->name, current->namelen);
		if (ret == 0)
			return current;
		if (ret < 0) {
			uint32_t left_off = current->left;
			if (left_off != 0) {
				current = to_prop_obj(left_off);
			} else if (alloc_if_needed) {
				uint32_t new_off = 0;
				struct prop_bt *new_bt = new_prop_bt(name, namelen, &new_off);
				if (!new_bt)
					return NULL;
				__sync_synchronize();
				current->left = new_off;
				return new_bt;
			} else {
				return NULL;
			}
		} else {
			uint32_t right_off = current->right;
			if (right_off != 0) {
				current = to_prop_obj(right_off);
			} else if (alloc_if_needed) {
				uint32_t new_off = 0;
				struct prop_bt *new_bt = new_prop_bt(name, namelen, &new_off);
				if (!new_bt)
					return NULL;
				__sync_synchronize();
				current->right = new_off;
				return new_bt;
			} else {
				return NULL;
			}
		}
	}
}

static struct prop_info *find_property(const char *name, int alloc_if_needed,
                                       const char *value, uint8_t valuelen)
{
	const char *remaining = name;
	struct prop_bt *current = root_node();

	while (1) {
		const char *sep = strchr(remaining, '.');
		int want_subtree = (sep != NULL);
		uint8_t substr_size = want_subtree ? (uint8_t)(sep - remaining) : (uint8_t)strlen(remaining);
		if (substr_size == 0)
			return NULL;

		struct prop_bt *root = NULL;
		uint32_t children_off = current->children;
		if (children_off != 0) {
			root = to_prop_obj(children_off);
		} else if (alloc_if_needed) {
			uint32_t new_off = 0;
			root = new_prop_bt(remaining, substr_size, &new_off);
			if (!root)
				return NULL;
			__sync_synchronize();
			current->children = new_off;
		} else {
			return NULL;
		}

		current = find_prop_bt(root, remaining, substr_size, alloc_if_needed);
		if (!current)
			return NULL;

		if (!want_subtree)
			break;
		remaining = sep + 1;
	}

	if (current->prop != 0)
		return to_prop_obj(current->prop);

	if (alloc_if_needed && value != NULL) {
		uint32_t new_off = 0;
		struct prop_info *pi = new_prop_info(name, (uint8_t)strlen(name), value, valuelen, &new_off);
		if (!pi)
			return NULL;
		__sync_synchronize();
		current->prop = new_off;
		return pi;
	}
	return NULL;
}

static void futex_wake(volatile uint32_t *p)
{
	syscall(SYS_futex, p, FUTEX_WAKE, INT_MAX, NULL, NULL, 0);
}

static int prop_set(const char *name, const char *value)
{
	if (!name || !value)
		return -1;
	size_t nlen = strlen(name);
	size_t vlen = strlen(value);
	if (nlen == 0 || nlen >= PROP_LONG_NAME_MAX || vlen >= PROP_VALUE_MAX)
		return -1;

	struct prop_info *pi = find_property(name, 1, value, (uint8_t)vlen);
	if (!pi)
		return -1;

	/* Update existing property value atomically per Bionic dirty-bit protocol */
	uint32_t old_serial = pi->serial;
	pi->serial = old_serial | 1U;
	__sync_synchronize();
	memcpy(pi->value, value, vlen);
	pi->value[vlen] = '\0';
	__sync_synchronize();
	pi->serial = ((uint32_t)vlen << 24) | ((old_serial + 2U) & 0x00ffffffU);
	futex_wake(&pi->serial);
	__sync_synchronize();
	g_pa->serial++;
	/* bionic waits here for new properties, e.g. hwservicemanager.ready */
	futex_wake(&g_pa->serial);
	return 0;
}

/* Same place and format as in the 8.1 port: one file per property */
#define PERSIST_DIR "/data/property"

static void save_persist(const char *name, const char *value)
{
	char tmp[] = PERSIST_DIR "/.temp.XXXXXX", path[PROP_LONG_NAME_MAX + 32];
	if (strchr(name, '/'))
		return;
	int fd = mkstemp(tmp);
	if (fd < 0)
		return;
	size_t len = strlen(value);
	int ok = write(fd, value, len) == (ssize_t)len;
	close(fd);
	snprintf(path, sizeof(path), PERSIST_DIR "/%s", name);
	if (!ok || rename(tmp, path))
		unlink(tmp);
}

static void load_persist(void)
{
	DIR *d = opendir(PERSIST_DIR);
	struct dirent *e;
	if (!d)
		return;
	while ((e = readdir(d))) {
		char path[PROP_LONG_NAME_MAX + 32], value[PROP_VALUE_MAX];
		if (strncmp(e->d_name, "persist.", 8))
			continue;
		snprintf(path, sizeof(path), PERSIST_DIR "/%s", e->d_name);
		int fd = open(path, O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
		if (fd < 0)
			continue;
		ssize_t n = read(fd, value, sizeof(value) - 1);
		close(fd);
		if (n < 0)
			continue;
		value[n] = '\0';
		prop_set(e->d_name, value);
	}
	closedir(d);
}

/* A request from a running Android process */
static int prop_request(const char *name, const char *value)
{
	if (!strncmp(name, "ctl.", 4))
		return 0;	/* no init services here */
	if (!strcmp(name, "sys.powerctl")) {
		int fd = open("/data/.pw5-powerctl", O_WRONLY | O_CREAT | O_CLOEXEC, 0600);
		if (fd >= 0)
			close(fd);
		fprintf(stderr, "pw5-prop-init: '%s' requested: leaving Android\n", value);
		return 0;
	}
	if (!strncmp(name, "ro.", 3)) {
		struct prop_info *pi = find_property(name, 0, NULL, 0);
		if (pi && pi->value[0])
			return -1;
	}
	int rc = prop_set(name, value);
	if (rc == 0 && !strncmp(name, "persist.", 8))
		save_persist(name, value);
	return rc;
}

static int recv_all(int fd, void *buf, size_t len)
{
	return recv(fd, buf, len, MSG_WAITALL) == (ssize_t)len ? 0 : -1;
}

static int recv_string(int fd, char *buf, size_t size)
{
	uint32_t len;
	if (recv_all(fd, &len, sizeof(len)) || len >= size || (len && recv_all(fd, buf, len)))
		return -1;
	buf[len] = '\0';
	return strlen(buf) == len ? 0 : -1;
}

static int load_prop_file(const char *path)
{
	FILE *fp = fopen(path, "r");
	if (!fp)
		return 0;
	char line[512];
	int count = 0;
	while (fgets(line, sizeof(line), fp)) {
		char *s = line;
		while (*s && isspace((unsigned char)*s)) s++;
		if (*s == '\0' || *s == '#')
			continue;
		char *eq = strchr(s, '=');
		if (!eq)
			continue;
		*eq = '\0';
		char *key = s;
		char *val = eq + 1;

		/* trim trailing whitespace from key and val */
		size_t klen = strlen(key);
		while (klen > 0 && isspace((unsigned char)key[klen - 1])) key[--klen] = '\0';
		while (*val && (*val == ' ' || *val == '\t')) val++;
		size_t vlen = strlen(val);
		while (vlen > 0 && (val[vlen - 1] == '\n' || val[vlen - 1] == '\r')) val[--vlen] = '\0';

		if (klen > 0 && klen < PROP_LONG_NAME_MAX && vlen < PROP_VALUE_MAX) {
			if (prop_set(key, val) == 0)
				count++;
		}
	}
	fclose(fp);
	fprintf(stderr, "pw5-prop-init: loaded %d properties from %s\n", count, path);
	return count;
}

static const char *get(const char *name)
{
	struct prop_info *pi = find_property(name, 0, NULL, 0);
	return pi && pi->value[0] ? pi->value : NULL;
}

/* Android 10's build files only hold ro.product.system.model and so on. Its init makes the usual names. */
static void derive_props(void)
{
	static const char *const what[] = { "brand", "device", "manufacturer", "model", "name" };
	static const char *const from[] = { "product", "product_services", "odm", "vendor", "system" };
	char name[64], value[PROP_VALUE_MAX];
	for (size_t i = 0; i < sizeof(what) / sizeof(*what); i++) {
		const char *v = NULL;
		snprintf(name, sizeof(name), "ro.product.%s", what[i]);
		if (get(name))
			continue;
		for (size_t j = 0; j < sizeof(from) / sizeof(*from) && !v; j++) {
			char n[64];
			snprintf(n, sizeof(n), "ro.product.%s.%s", from[j], what[i]);
			v = get(n);
		}
		if (v)
			prop_set(name, v);
	}
	if (!get("ro.build.fingerprint")) {
		const char *p[] = { get("ro.product.brand"), get("ro.product.name"), get("ro.product.device"),
			get("ro.build.version.release"), get("ro.build.id"), get("ro.build.version.incremental"),
			get("ro.build.type"), get("ro.build.tags") };
		for (size_t i = 0; i < 8; i++)
			if (!p[i])
				p[i] = "unknown";
		if (snprintf(value, sizeof(value), "%s/%s/%s:%s/%s/%s:%s/%s", p[0], p[1], p[2], p[3], p[4], p[5],
			     p[6], p[7]) < (int)sizeof(value))
			prop_set("ro.build.fingerprint", value);
		else
			fprintf(stderr, "pw5-prop-init: fingerprint is too long\n");
	}
}

int main(int argc, char **argv)
{
	const char *prop_file = "/dev/__properties__";
	const char *sock_path = "/dev/socket/property_service";
	int selftest = 0;
	const char *extra_files[8];
	int n_extra = 0;

	for (int i = 1; i < argc; i++) {
		if (!strcmp(argv[i], "--selftest")) selftest = 1;
		else if (!strcmp(argv[i], "--file") && i + 1 < argc) prop_file = argv[++i];
		else if (!strcmp(argv[i], "--sock") && i + 1 < argc) sock_path = argv[++i];
		else if (!strcmp(argv[i], "--load") && i + 1 < argc && n_extra < 8) extra_files[n_extra++] = argv[++i];
	}

	signal(SIGINT, handle_sig);
	signal(SIGTERM, handle_sig);
	signal(SIGPIPE, SIG_IGN);

	unlink(prop_file);
	int fd = open(prop_file, O_RDWR | O_CREAT | O_EXCL, 0644);
	if (fd < 0) {
		fprintf(stderr, "pw5-prop-init: open(%s): %s\n", prop_file, strerror(errno));
		return 1;
	}
	if (fchmod(fd, 0644) < 0 || ftruncate(fd, PA_SIZE) < 0) {
		fprintf(stderr, "pw5-prop-init: setup(%s): %s\n", prop_file, strerror(errno));
		close(fd);
		return 1;
	}

	void *mem = mmap(NULL, PA_SIZE, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
	close(fd);
	if (mem == MAP_FAILED) {
		fprintf(stderr, "pw5-prop-init: mmap(%s): %s\n", prop_file, strerror(errno));
		return 1;
	}

	memset(mem, 0, PA_SIZE);
	g_pa = (struct prop_area *)mem;
	g_pa->magic = PROP_AREA_MAGIC;
	g_pa->version = PROP_AREA_VERSION;
	/* Reserve root prop_bt at data[0] */
	g_pa->bytes_used = BIONIC_ALIGN(sizeof(struct prop_bt), sizeof(uint32_t));

	if (n_extra > 0) {
		for (int i = 0; i < n_extra; i++)
			load_prop_file(extra_files[i]);
	} else {
		load_prop_file("/system/etc/prop.default");
		load_prop_file("/system/build.prop");
		load_prop_file("/vendor/default.prop");
		load_prop_file("/vendor/build.prop");
		load_prop_file("/product/build.prop");
		load_prop_file("/system/etc/pw5.prop");
	}

	load_persist();
	derive_props();
	/* Last, so that an old saved value can never switch these on */
	prop_set("ro.property_service.version", "2");
	prop_set("ro.boot.selinux", "disabled");
	prop_set("ro.apex.updatable", "false");

	if (selftest) {
		struct prop_info *p = find_property("ro.apex.updatable", 0, NULL, 0);
		int ok = g_pa->magic == PROP_AREA_MAGIC && p && !strcmp(p->value, "false") &&
			 sizeof(struct prop_area) == PA_HEADER_SIZE;
		printf("selftest %s, bytes_used=%u\n", ok ? "OK" : "FAILED", g_pa->bytes_used);
		return ok ? 0 : 1;
	}

	/* Start /dev/socket/property_service listener for live setprop requests */
	unlink(sock_path);
	int sfd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
	if (sfd < 0) {
		fprintf(stderr, "pw5-prop-init: socket: %s\n", strerror(errno));
		return 1;
	}
	struct sockaddr_un addr;
	memset(&addr, 0, sizeof(addr));
	addr.sun_family = AF_UNIX;
	strncpy(addr.sun_path, sock_path, sizeof(addr.sun_path) - 1);
	if (bind(sfd, (struct sockaddr *)&addr, sizeof(addr)) < 0 ||
	    listen(sfd, 16) < 0) {
		fprintf(stderr, "pw5-prop-init: bind/listen(%s): %s\n", sock_path, strerror(errno));
		close(sfd);
		return 1;
	}
	chmod(sock_path, 0666);
	fprintf(stderr, "pw5-prop-init: ready (%s, bytes_used=%u, sock=%s)\n",
	        prop_file, g_pa->bytes_used, sock_path);

	while (g_running) {
		int cfd = accept(sfd, NULL, NULL);
		if (cfd < 0) {
			if (errno == EINTR)
				continue;
			break;
		}
		/* One stuck client must not block everybody else */
		struct timeval tv = { .tv_sec = 2 };
		setsockopt(cfd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
		setsockopt(cfd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
		uint32_t cmd = 0;
		if (recv_all(cfd, &cmd, sizeof(cmd))) {
			close(cfd);
			continue;
		}
		if (cmd == PROP_MSG_SETPROP) {
			struct prop_msg msg;
			if (!recv_all(cfd, msg.name, sizeof(msg.name) + sizeof(msg.value))) {
				msg.name[PROP_NAME_MAX - 1] = '\0';
				msg.value[PROP_VALUE_MAX - 1] = '\0';
				prop_request(msg.name, msg.value);
			}
		} else if (cmd == PROP_MSG_SETPROP2) {
			char name[PROP_LONG_NAME_MAX], value[PROP_VALUE_MAX];
			int32_t rc = PROP_ERROR;
			if (!recv_string(cfd, name, sizeof(name)) && !recv_string(cfd, value, sizeof(value)) &&
			    !prop_request(name, value))
				rc = 0;
			if (write(cfd, &rc, sizeof(rc)) < 0) { /* the client gave up */ }
		}
		close(cfd);
	}

	close(sfd);
	unlink(sock_path);
	munmap(mem, PA_SIZE);
	return 0;
}
