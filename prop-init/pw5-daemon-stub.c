/*
 * Minimal, 100% safe no-op NativeDaemonConnector responder for Android 5.1
 * on Kindle Paperwhite 5 (bellatrix).
 *
 * Usage: pw5-daemon-stub <socket_path>
 * Example:
 *   pw5-daemon-stub /dev/socket/netd
 *   pw5-daemon-stub /dev/socket/vold
 *
 * Zero iptables, zero routing, zero mounts, zero kernel side effects.
 * Replies "200 <seq> OK\0" to every NUL- or newline-terminated command.
 */

#include <errno.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

#define MAX_CLIENTS 16
#define BUF_SIZE 4096

struct client {
    int fd;
    char buf[BUF_SIZE];
    size_t len;
};

static int write_all(int fd, const char *data, size_t len) {
    size_t off = 0;
    while (off < len) {
        ssize_t n = write(fd, data + off, len - off);
        if (n < 0) {
            if (errno == EINTR)
                continue;
            return -1;
        }
        off += (size_t)n;
    }
    return 0;
}

static unsigned long parse_seq(const char *cmd) {
    const char *p = cmd;
    unsigned long seq = 0;
    int saw_digit = 0;

    while (*p == ' ' || *p == '\t')
        p++;
    while (*p >= '0' && *p <= '9') {
        saw_digit = 1;
        seq = seq * 10 + (unsigned long)(*p - '0');
        p++;
    }
    if (!saw_digit || (*p != '\0' && *p != ' ' && *p != '\t'))
        return 0;
    return seq;
}

/* Is the Kindle online? Read-only: looks for a default route. */
static int kindle_online(void) {
    char line[256], iface[32];
    unsigned long dest, gw, flags, mask;
    int up = 0;
    FILE *f = fopen("/proc/net/route", "r");
    if (!f)
        return 0;
    while (fgets(line, sizeof(line), f)) {
        if (sscanf(line, "%31s %lx %lx %lx %*s %*s %*s %lx", iface, &dest, &gw, &flags, &mask) == 5 &&
            dest == 0 && mask == 0 && (flags & 1))
            up = 1;
    }
    fclose(f);
    return up;
}

static int is_netd;
static int link_up;

static int process_buffer(struct client *c) {
    size_t start = 0;
    size_t i;

    for (i = 0; i < c->len; i++) {
        if (c->buf[i] == '\0' || c->buf[i] == '\n') {
            c->buf[i] = '\0';
            if (i > start) {
                char resp[96];
                unsigned long seq = parse_seq(c->buf + start);
                /* vold: the SD card is a plain directory, always mounted (state 4) */
                if (strstr(c->buf + start, " volume list")) {
                    int n = snprintf(resp, sizeof(resp), "110 %lu sdcard /storage/sdcard 4", seq);
                    if (write_all(c->fd, resp, (size_t)n + 1) < 0)
                        return -1;
                }
                /* netd: one pretend card, eth0, that is up while the Kindle is online. Android's
                 * sockets use the Kindle's own routes; nothing named eth0 really exists. */
                if (is_netd && strstr(c->buf + start, " interface list")) {
                    int n = snprintf(resp, sizeof(resp), "110 %lu eth0", seq);
                    if (write_all(c->fd, resp, (size_t)n + 1) < 0)
                        return -1;
                } else if (is_netd && strstr(c->buf + start, " interface getcfg ")) {
                    int n = snprintf(resp, sizeof(resp),
                                     "213 %lu 02:00:00:00:00:01 10.0.2.15 24 up broadcast multicast%s",
                                     seq, link_up ? " running" : "");
                    if (write_all(c->fd, resp, (size_t)n + 1) < 0)
                        return -1;
                    start = i + 1;
                    continue;
                }
                int rlen = snprintf(resp, sizeof(resp), "200 %lu OK", seq);
                if (rlen > 0 && (size_t)rlen < sizeof(resp)) {
                    /* Include trailing NUL byte for NativeDaemonConnector */
                    if (write_all(c->fd, resp, (size_t)rlen + 1) < 0)
                        return -1;
                }
            }
            start = i + 1;
        }
    }

    if (start > 0) {
        size_t rem = c->len - start;
        if (rem > 0)
            memmove(c->buf, c->buf + start, rem);
        c->len = rem;
    } else if (c->len >= BUF_SIZE - 1) {
        /* Drop oversized unterminated line to avoid getting stuck */
        c->len = 0;
    }
    return 0;
}

int main(int argc, char **argv) {
    const char *sock_path;
    struct sockaddr_un addr;
    struct client clients[MAX_CLIENTS];
    struct pollfd pfds[MAX_CLIENTS + 1];
    int lfd;
    int i;

    if (argc != 2 || argv[1][0] == '\0') {
        fprintf(stderr, "Usage: %s <socket_path>\n", argv[0]);
        return 1;
    }
    sock_path = argv[1];
    is_netd = strlen(sock_path) >= 5 && !strcmp(sock_path + strlen(sock_path) - 5, "/netd");
    link_up = kindle_online();
    if (strlen(sock_path) >= sizeof(addr.sun_path)) {
        fprintf(stderr, "pw5-daemon-stub: socket path too long: %s\n", sock_path);
        return 1;
    }

    signal(SIGPIPE, SIG_IGN);

    unlink(sock_path);
    lfd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (lfd < 0) {
        perror("socket");
        return 1;
    }

    memset(&addr, 0, sizeof(addr));
    addr.sun_family = AF_UNIX;
    strcpy(addr.sun_path, sock_path);

    if (bind(lfd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        perror("bind");
        close(lfd);
        return 1;
    }

    if (chmod(sock_path, 0666) < 0) {
        perror("chmod");
    }

    if (listen(lfd, MAX_CLIENTS) < 0) {
        perror("listen");
        close(lfd);
        return 1;
    }

    fprintf(stderr, "pw5-daemon-stub: listening on %s\n", sock_path);
    fflush(stderr);

    for (i = 0; i < MAX_CLIENTS; i++) {
        clients[i].fd = -1;
        clients[i].len = 0;
    }

    for (;;) {
        int nfds = 0;
        int pmap[MAX_CLIENTS + 1];

        pfds[nfds].fd = lfd;
        pfds[nfds].events = POLLIN;
        pfds[nfds].revents = 0;
        pmap[nfds] = -1;
        nfds++;

        for (i = 0; i < MAX_CLIENTS; i++) {
            if (clients[i].fd >= 0) {
                pfds[nfds].fd = clients[i].fd;
                pfds[nfds].events = POLLIN;
                pfds[nfds].revents = 0;
                pmap[nfds] = i;
                nfds++;
            }
        }

        if (poll(pfds, (nfds_t)nfds, is_netd ? 5000 : -1) < 0) {
            if (errno == EINTR)
                continue;
            perror("poll");
            break;
        }

        if (is_netd && kindle_online() != link_up) {
            char ev[48];
            int n;
            link_up = !link_up;
            n = snprintf(ev, sizeof(ev), "600 Iface linkstate eth0 %s", link_up ? "up" : "down");
            for (i = 0; i < MAX_CLIENTS; i++)
                if (clients[i].fd >= 0)
                    (void)write_all(clients[i].fd, ev, (size_t)n + 1);
        }

        for (i = 0; i < nfds; i++) {
            if (pfds[i].revents == 0)
                continue;

            if (pmap[i] == -1) {
                if (pfds[i].revents & POLLIN) {
                    int cfd = accept(lfd, NULL, NULL);
                    if (cfd >= 0) {
                        int slot = -1;
                        int j;
                        for (j = 0; j < MAX_CLIENTS; j++) {
                            if (clients[j].fd < 0) {
                                slot = j;
                                break;
                            }
                        }
                        if (slot >= 0) {
                            clients[slot].fd = cfd;
                            clients[slot].len = 0;
                        } else {
                            close(cfd);
                        }
                    }
                }
            } else {
                struct client *c = &clients[pmap[i]];
                if (pfds[i].revents & (POLLIN | POLLHUP | POLLERR)) {
                    ssize_t n = read(c->fd, c->buf + c->len, BUF_SIZE - 1 - c->len);
                    if (n <= 0) {
                        if (n < 0 && errno == EINTR)
                            continue;
                        close(c->fd);
                        c->fd = -1;
                        c->len = 0;
                    } else {
                        c->len += (size_t)n;
                        c->buf[c->len] = '\0';
                        if (process_buffer(c) < 0) {
                            close(c->fd);
                            c->fd = -1;
                            c->len = 0;
                        }
                    }
                }
            }
        }
    }

    for (i = 0; i < MAX_CLIENTS; i++) {
        if (clients[i].fd >= 0)
            close(clients[i].fd);
    }
    close(lfd);
    unlink(sock_path);
    return 0;
}
