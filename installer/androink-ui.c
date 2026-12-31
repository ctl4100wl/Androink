/* SPDX-License-Identifier: GPL-2.0
 * androink-ui: a touch window for shell scripts on the Kindle. It speaks to the X server itself, so it
 * needs no library of the Kindle's.
 *
 *   stdin, one command a line               stdout
 *   T title                                 the key of the button that was tapped
 *   P paragraph
 *   B key<TAB>label[<TAB>second line]
 *   G percent (-1: none)
 *   L line in small letters under the bar (a log; up to 16)
 *   S      show all of the above as a new page
 *   Q      quit
 *
 * androink-ui --releases < json : GitHub's release list as lines "tag|prerelease|asset|size|sha256|url"
 * androink-ui --notes TAG < json : the text of that release, one paragraph a line, without its markup.
 *                               What is new comes first.
 */
#include <errno.h>
#include <poll.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>
#include "font.h"

/* ---- GitHub's JSON ---- */
static char *js, *jp;
static int lines;	/* keep the line ends in strings */
static void j_ws(void) { while (*jp && strchr(" \t\r\n", *jp)) jp++; }
static int j_str(char *o, size_t n)
{
	size_t k = 0;
	if (*jp != '"') return -1;
	for (jp++; *jp && *jp != '"'; jp++) {
		char c = *jp;
		if (c == '\\') {
			if (!*++jp) return -1;
			c = *jp;
			if (c == 'u') {
				unsigned v = 0;
				for (int i = 0; i < 4; i++) { if (!*++jp) return -1; v = v * 16 + (*jp <= '9' ? *jp - '0' : (*jp | 32) - 'a' + 10); }
				c = v == 0x2018 || v == 0x2019 ? '\'' : v == 0x201c || v == 0x201d ? '"' : v == 0x2013 || v == 0x2014 ? '-' : v < 127 && v > 31 ? (char)v : '?';
			}
			else if (c == 'n' && lines) c = '\n';
			else if (strchr("nrtbf", c)) c = ' ';
		}
		if (o && k + 1 < n) o[k++] = c;
	}
	if (o) o[k] = 0;
	if (*jp != '"') return -1;
	jp++;
	return 0;
}
struct rel { char body[16000], tag[80], pre[8], draft[8]; struct { char name[120], size[24], dig[80], url[400]; } a[24]; int n; };
static int j_val(struct rel *r, int depth, const char *key);
static int j_obj(struct rel *r, int depth)	/* depth 1: a release, 2: an asset, 9: something else */
{
	char k[64];
	for (jp++, j_ws(); *jp != '}'; j_ws()) {
		if (*jp == ',') { jp++; j_ws(); }
		if (j_str(k, sizeof k)) return -1;
		j_ws();
		if (*jp++ != ':') return -1;
		j_ws();
		if (j_val(r, depth, k)) return -1;
	}
	jp++;
	return 0;
}
static int j_val(struct rel *r, int depth, const char *key)
{
	char skip[4], *o = skip; size_t n = sizeof skip;
#define TAKE(d, name, field) if (depth == d && !strcmp(key, name)) { o = field; n = sizeof field; }
	TAKE(1, "tag_name", r->tag) TAKE(1, "prerelease", r->pre) TAKE(1, "draft", r->draft) TAKE(1, "body", r->body)
	if (depth == 2 && r->n < 24) {
		TAKE(2, "name", r->a[r->n].name) TAKE(2, "size", r->a[r->n].size)
		TAKE(2, "digest", r->a[r->n].dig) TAKE(2, "browser_download_url", r->a[r->n].url)
	}
	if (*jp == '"') return j_str(o, n);
	if (*jp == '{') return j_obj(r, 9);
	if (*jp == '[') {
		int assets = depth == 1 && !strcmp(key, "assets");
		for (jp++, j_ws(); *jp != ']'; j_ws()) {
			if (*jp == ',') { jp++; j_ws(); }
			if (assets && *jp == '{') {
				if (j_obj(r, 2)) return -1;
				if (r->n < 24) r->n++;
			} else if (j_val(r, 9, "")) return -1;
		}
		jp++;
		return 0;
	}
	size_t k = 0;
	char *b = jp;
	while (*jp && !strchr(",]} \t\r\n", *jp)) { if (k + 1 < n) o[k++] = *jp; jp++; }
	o[k] = 0;
	return jp == b ? -1 : 0;
}
static int plain(const char *s, const char *more)	/* these go into file names and commands */
{
	if (!*s) return 0;
	for (; *s; s++) if (!strchr("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789._-", *s) && !strchr(more, *s)) return 0;
	return 1;
}
static void note_line(const char *s, const char *e)
{
	char o[590]; size_t n = 0; const char *b = s;
	while (s < e && (*s == '#' || *s == ' ')) s++;
	if (s == e || !strncmp(s, "SHA-256", 7)) return;
	for (; s < e && n + 1 < sizeof o; s++) {
		if (*s == '`' || (*s == '*' && (s[1] != ' ' || (s > b && s[-1] == '*')))) continue;
		if (*s == '[') continue;		/* [text](address): only the text */
		if (*s == ']') { if (s[1] == '(') while (s < e && *s != ')') s++; continue; }
		if ((*s & 0xc0) == 0x80) continue;	/* the rest of a UTF-8 letter */
		o[n++] = *s & 0x80 ? '?' : *s;
	}
	while (n && o[n - 1] == ' ') n--;
	o[n] = 0;
	if (n) puts(o);
}
static void notes(const char *b)
{
	const char *l, *e, *from = b;
	for (l = b; *l; l = *e ? e + 1 : e) {
		e = l + strcspn(l, "\n");
		const char *t = l + strspn(l, "#* ");
		if (!strncmp(t, "New ", 4) || !strncmp(t, "New:", 4) || !strncmp(t, "What's new", 10)) { from = l; break; }
	}
	for (l = from; *l; l = *e ? e + 1 : e) { e = l + strcspn(l, "\n"); note_line(l, e); }
	for (l = b; l < from; l = e + 1) { e = l + strcspn(l, "\n"); note_line(l, e); }
}
static int releases(const char *tag)
{
	lines = tag != NULL;
	size_t n = 0, k;
	js = malloc(4 << 20);
	while (n < (4 << 20) - 1 && (k = fread(js + n, 1, (4 << 20) - 1 - n, stdin)) > 0) n += k;
	js[n] = 0; jp = js; j_ws();
	if (*jp++ != '[') return 1;
	for (j_ws(); *jp != ']'; j_ws()) {
		static struct rel r;
		memset(&r, 0, sizeof r);
		if (*jp == ',') { jp++; j_ws(); }
		if (*jp != '{' || j_obj(&r, 1)) return 1;
		if (!strcmp(r.draft, "true") || !plain(r.tag, "")) continue;
		if (tag) { if (!strcmp(r.tag, tag)) { notes(r.body); return 0; } continue; }
		for (int i = 0; i < r.n; i++) {
			const char *d = !strncmp(r.a[i].dig, "sha256:", 7) ? r.a[i].dig + 7 : "";
			if (plain(r.a[i].name, "") && plain(r.a[i].size, "") && strlen(d) == 64 && plain(d, "") && plain(r.a[i].url, ":/%"))
				printf("%s|%s|%s|%s|%s|%s\n", r.tag, r.pre, r.a[i].name, r.a[i].size, d, r.a[i].url);
		}
	}
	return 0;
}

/* ---- X, only what is needed ---- */
static int xs, bpp, depth, lsb;
static uint32_t root, visual, base, win, gc;
static unsigned W, H, maxreq;
static uint8_t *cv;	/* the window's picture, one grey byte per pixel */

static void die(const char *m) { fprintf(stderr, "androink-ui: %s\n", m); exit(2); }
static void wr(const void *p, size_t n)
{
	while (n) { ssize_t k = write(xs, p, n); if (k < 0 && errno == EINTR) continue; if (k <= 0) die("the X server is gone"); p = (const char *)p + k; n -= k; }
}
static void rd(void *p, size_t n)
{
	while (n) { ssize_t k = read(xs, p, n); if (k < 0 && errno == EINTR) continue; if (k <= 0) die("the X server is gone"); p = (char *)p + k; n -= k; }
}
static int xauth(uint8_t *cookie)
{
	const char *f = getenv("XAUTHORITY"); char b[256];
	if (!f) { snprintf(b, sizeof b, "%s/.Xauthority", getenv("HOME") ? getenv("HOME") : "/"); f = b; }
	FILE *h = fopen(f, "rb");
	if (!h) return 0;
	for (;;) {	/* family, then address, number, name, data: each with a 16 bit big endian length */
		uint8_t t[2], v[4][256]; int l[4];
		if (fread(t, 1, 2, h) != 2) break;
		for (int i = 0; i < 4; i++) {
			if (fread(t, 1, 2, h) != 2) goto out;
			l[i] = t[0] << 8 | t[1];
			if (l[i] > 255 || fread(v[i], 1, l[i], h) != (size_t)l[i]) goto out;
		}
		if (l[2] == 18 && !memcmp(v[2], "MIT-MAGIC-COOKIE-1", 18) && l[3] == 16) { memcpy(cookie, v[3], 16); fclose(h); return 1; }
	}
out:
	fclose(h);
	return 0;
}
static void prop(uint32_t atom, const char *s)
{
	uint32_t n = strlen(s), r[6] = { 18 | (6 + (n + 3) / 4) << 16, win, atom, 31, 8, n }, z = 0;
	wr(r, 24); wr(s, n); wr(&z, -n & 3);
}
static void x_open(void)
{
	struct sockaddr_un a = { .sun_family = AF_UNIX };
	const char *d = getenv("DISPLAY"), *c = d ? strchr(d, ':') : NULL;
	uint8_t cookie[16], h[8], *b;
	int auth = xauth(cookie);
	snprintf(a.sun_path, sizeof a.sun_path, "/tmp/.X11-unix/X%d", c ? atoi(c + 1) : 0);
	xs = socket(AF_UNIX, SOCK_STREAM, 0);
	if (connect(xs, (void *)&a, sizeof a)) die("no X server");
	uint16_t s[6] = { 'l', 11, 0, auth ? 18 : 0, auth ? 16 : 0, 0 };
	wr(s, 12);
	if (auth) { wr("MIT-MAGIC-COOKIE-1\0\0", 20); wr(cookie, 16); }
	rd(h, 8);
	unsigned n = (h[6] | h[7] << 8) * 4;
	b = malloc(n + 1); rd(b, n);
	if (h[0] != 1) die("the X server refused the connection");
#define U16(p) ((p)[0] | (p)[1] << 8)
#define U32(p) ((uint32_t)(p)[0] | (p)[1] << 8 | (p)[2] << 16 | (uint32_t)(p)[3] << 24)
	base = U32(b + 4); maxreq = U16(b + 18) * 4; lsb = b[22] == 0;
	unsigned vend = (U16(b + 16) + 3) & ~3u, nf = b[21];
	uint8_t *f = b + 32 + vend, *r = f + nf * 8;
	root = U32(r); W = U16(r + 20); H = U16(r + 22); visual = U32(r + 32); depth = r[38];
	for (unsigned i = 0; i < nf; i++) if (f[i * 8] == depth) bpp = f[i * 8 + 1];
	if (bpp != 8 && bpp != 16 && bpp != 32) die("unknown pixel format");
	free(b);
	if (getenv("UI_SIZE")) sscanf(getenv("UI_SIZE"), "%ux%u", &W, &H);	/* tests on a PC */
	win = base; gc = base + 1;
	/* CreateWindow: white background, no border; exposure, button and size events */
	uint32_t cw[10] = { 1 | 10 << 16 | (uint32_t)depth << 8, win, root, 0, W | H << 16, 0 | 1 << 16, visual, 0x2 | 0x800, bpp == 16 ? 0xffff : 0xffffff, 1 << 15 | 1 << 16 | 1 << 2 | 1 << 3 | 1 << 17 };
	wr(cw, 40);
	/* The Kindle's window manager reads this name: an application, no bars, upright */
	prop(39, "L:A_N:application_ID:com.androink.installer_PC:N_O:U");
	uint32_t cg[4] = { 55 | 4 << 16, gc, win, 0 };
	wr(cg, 16);
	uint32_t m[2] = { 8 | 2 << 16, win };
	wr(m, 8);
	cv = malloc((size_t)W * H);
	memset(cv, 255, (size_t)W * H);
}
static void put(int x0, int y0, int w, int h)
{
	if (x0 < 0) { w += x0; x0 = 0; }
	if (y0 < 0) { h += y0; y0 = 0; }
	if (x0 + w > (int)W) w = W - x0;
	if (y0 + h > (int)H) h = H - y0;
	if (w <= 0 || h <= 0) return;
	unsigned st = ((unsigned)w * bpp / 8 + 3) & ~3u, rows = (maxreq - 24) / st;
	uint8_t *o = calloc(1, st * rows);
	while (h > 0) {
		unsigned n = (unsigned)h < rows ? (unsigned)h : rows;
		for (unsigned y = 0; y < n; y++) {
			const uint8_t *s = cv + (size_t)(y0 + y) * W + x0; uint8_t *d = o + y * st;
			for (int x = 0; x < w; x++) {
				unsigned g = s[x];
				if (bpp == 8) d[x] = g;
				else if (bpp == 16) { unsigned v = (g >> 3) << 11 | (g >> 2) << 5 | g >> 3; d[x * 2 + !lsb] = v; d[x * 2 + lsb] = v >> 8; }
				else { d[x * 4] = d[x * 4 + 1] = d[x * 4 + 2] = d[x * 4 + 3] = g; }
			}
		}
		uint32_t r[6] = { 72 | 2 << 8 | (6 + st * n / 4) << 16, win, gc, (uint32_t)w | n << 16, (uint32_t)x0 | (uint32_t)y0 << 16, (uint32_t)depth << 8 };
		wr(r, 24); wr(o, st * n);
		y0 += n; h -= n;
	}
	free(o);
}

/* A window that is mapped again counts as a new application: the window manager puts it on top and gives it the
   taps. Needed because the library brings the home screen back in front once the script it opened has ended. */
static void to_front(void)
{
	uint32_t m[4] = { 10 | 2 << 16, win, 8 | 2 << 16, win };	/* UnmapWindow, MapWindow */
	wr(m, 16);
}
static volatile sig_atomic_t raise_now;
static void on_usr1(int s) { (void)s; raise_now = 1; }

/* ---- drawing ---- */
static void box(int x, int y, int w, int h, int g)
{
	for (int j = y < 0 ? 0 : y; j < y + h && j < (int)H; j++)
		for (int i = x < 0 ? 0 : x; i < x + w && i < (int)W; i++) cv[(size_t)j * W + i] = g;
}
static const struct glyph *gl(const struct font *f, char c) { return &f->g[(c < 32 || c > 126 ? '?' : c) - 32]; }
static void text(const struct font *f, int x, int y, const char *s, int n, int ink)
{
	for (; n-- && *s; s++) {
		const struct glyph *g = gl(f, *s);
		for (int j = 0; j < g->h; j++) for (int i = 0; i < g->w; i++) {
			int X = x + g->x + i, Y = y + f->asc - g->y + j, a = f->d[g->at + j * g->w + i];
			if (a && X >= 0 && Y >= 0 && X < (int)W && Y < (int)H) { uint8_t *p = cv + (size_t)Y * W + X; *p += (ink - *p) * a / 255; }
		}
		x += g->adv;
	}
}
static int fit(const struct font *f, const char *s, int w)	/* how many characters fit, whole words if possible */
{
	int n = 0, sp = 0, x = 0;
	for (; s[n]; n++) {
		if (s[n] == ' ') sp = n;
		x += gl(f, s[n])->adv;
		if (x > w) return sp ? sp : n ? n : 1;
	}
	return n;
}
static int para(const struct font *f, int x, int y, int w, const char *s, int ink)
{
	int lh = f->px * 4 / 3;
	if (!*s) return y + lh / 2;
	while (*s) { int n = fit(f, s, w); text(f, x, y, s, n, ink); y += lh; s += n; while (*s == ' ') s++; }
	return y;
}

#define MAXB 14
#define MAXL 16
struct page { char title[120], par[24][600], log[MAXL][160]; int np, pct, nb, nl; struct { char key[40], label[160], sub[200]; int x, y, w, h; } b[MAXB]; };
static struct page cur, next;
static const int M = 60;

static void button(int i, int down)
{
	int x = cur.b[i].x, y = cur.b[i].y, w = cur.b[i].w, h = cur.b[i].h, bg = down ? 0 : 255, ink = down ? 255 : 0;
	int two = cur.b[i].sub[0] != 0, tw = w - 60, ty = y + (h - (two ? 98 : 50)) / 2;
	box(x, y, w, h, 0); box(x + 3, y + 3, w - 6, h - 6, bg);
	text(&f_bold, x + 30, ty, cur.b[i].label, fit(&f_bold, cur.b[i].label, tw), ink);
	if (two) text(&f_small, x + 30, ty + 56, cur.b[i].sub, fit(&f_small, cur.b[i].sub, tw), ink);
}
static int bar_y, low_y;	/* the bar and the log are between these two */
static void bar(void)
{
	box(M, bar_y, W - 2 * M, 50, 0); box(M + 3, bar_y + 3, W - 2 * M - 6, 44, 255);
	box(M + 8, bar_y + 8, (W - 2 * M - 16) * cur.pct / 100, 34, 0);
}
static void live(void)	/* the bar and the log */
{
	int y = bar_y;
	box(M, y, W - 2 * M, low_y - y, 255);
	if (cur.pct >= 0) { bar(); y += 70; }
	for (int i = 0; i < cur.nl && y + 40 <= low_y; i++, y += 40) text(&f_small, M, y, cur.log[i], fit(&f_small, cur.log[i], W - 2 * M), 0);
}
static void draw(void)
{
	int y = M, gap = 22, hsum = 0;
	memset(cv, 255, (size_t)W * H);
	text(&f_title, M, y, cur.title, fit(&f_title, cur.title, W - 2 * M), 0);
	y += 92; box(M, y, W - 2 * M, 4, 0); y += 34;
	for (int i = 0; i < cur.np; i++) y = para(&f_text, M, y, W - 2 * M, cur.par[i], 0) + 12;
	bar_y = y + 14;
	if (cur.pct >= 0) y += 100;
	for (int i = 0; i < cur.nb; i++) hsum += (cur.b[i].h = cur.b[i].sub[0] ? 134 : 104) + gap;
	y = (int)H - M - hsum + gap > y + 20 ? (int)H - M - hsum + gap : y + 20;	/* buttons sit at the bottom, near the thumb */
	low_y = y - 10;
	if (cur.pct >= 0 || cur.nl) live();
	for (int i = 0; i < cur.nb; i++) { cur.b[i].x = M; cur.b[i].w = W - 2 * M; cur.b[i].y = y; y += cur.b[i].h + gap; button(i, 0); }
	put(0, 0, W, H);
	if (getenv("UI_DUMP")) {	/* tests: the page as a picture, and where its buttons are */
		char f[300]; static int page;
		snprintf(f, sizeof f, "%s%02d.pgm", getenv("UI_DUMP"), ++page);
		FILE *o = fopen(f, "wb");
		if (o) { fprintf(o, "P5 %u %u 255\n", W, H); fwrite(cv, 1, (size_t)W * H, o); fclose(o); }
		for (int i = 0; i < cur.nb; i++) fprintf(stderr, "BUTTON %d %s %d %d %u\n", page, cur.b[i].key, cur.b[i].x + cur.b[i].w / 2, cur.b[i].y + cur.b[i].h / 2, win);
		fprintf(stderr, "PAGE %d %s\n", page, cur.title);
	}
}
static void clear_next(void) { memset(&next, 0, sizeof next); next.pct = -1; }
static int command(char *s)
{
	char *a = s[0] && s[1] == ' ' ? s + 2 : s + strlen(s);
	switch (s[0]) {
	case 'T': snprintf(next.title, sizeof next.title, "%s", a); break;
	case 'P': if (next.np < 24) snprintf(next.par[next.np++], sizeof next.par[0], "%s", a); break;
	case 'L': if (next.nl < MAXL) snprintf(next.log[next.nl++], sizeof next.log[0], "%s", a); break;
	case 'G': next.pct = atoi(a); if (next.pct > 100) next.pct = 100; break;
	case 'B':
		if (next.nb < MAXB) {
			char *l = strchr(a, '\t'), *u = NULL;
			if (l) { *l++ = 0; u = strchr(l, '\t'); if (u) *u++ = 0; }
			snprintf(next.b[next.nb].key, sizeof next.b[0].key, "%s", a);
			snprintf(next.b[next.nb].label, sizeof next.b[0].label, "%s", l ? l : a);
			snprintf(next.b[next.nb++].sub, sizeof next.b[0].sub, "%s", u ? u : "");
		}
		break;
	case 'S': {
		/* only the bar or the log moved: repaint just those, a whole page would flash */
		struct page *c = &cur;
		int same = c->pct >= 0 && next.pct >= 0 && c->np == next.np && c->nb == next.nb && !strcmp(c->title, next.title) && !memcmp(c->par, next.par, sizeof c->par);
		for (int i = 0; same && i < c->nb; i++) same = !strcmp(c->b[i].key, next.b[i].key) && !strcmp(c->b[i].label, next.b[i].label);
		if (same) {
			if (c->pct == next.pct && c->nl == next.nl && !memcmp(c->log, next.log, sizeof c->log)) { clear_next(); break; }
			c->pct = next.pct; c->nl = next.nl; memcpy(c->log, next.log, sizeof c->log);
			live(); put(M, bar_y, W - 2 * M, low_y - bar_y);
		}
		else { cur = next; draw(); }
		clear_next();
		break;
	}
	case 'Q': return 1;
	}
	return 0;
}
int main(int c, char **v)
{
	char line[1024]; size_t n = 0; int down = -1, skip = 0, covered = 0;
	if (c > 1 && !strcmp(v[1], "--releases")) return releases(NULL);
	if (c > 2 && !strcmp(v[1], "--notes")) return releases(v[2]);
	x_open(); clear_next(); cur = next;
	time_t born = time(NULL);
	struct sigaction sa = { .sa_handler = on_usr1 };
	sigaction(SIGUSR1, &sa, NULL);
	for (;;) {
		struct pollfd p[2] = { { xs, POLLIN, 0 }, { 0, POLLIN, 0 } };
		if (raise_now) { raise_now = 0; to_front(); }
		int k0 = poll(p, 2, covered ? 700 : -1);
		if (k0 < 0) { if (errno == EINTR) continue; return 1; }
		if (k0 == 0) { covered = 0; to_front(); continue; }
		if (p[1].revents) {
			char b[512]; ssize_t k = read(0, b, sizeof b);
			if (k <= 0) return 0;	/* the script ended */
			for (ssize_t i = 0; i < k; i++) {
				if (b[i] == '\n') { line[n] = 0; if (!skip && command(line)) return 0; n = 0; skip = 0; }
				else if (n + 1 < sizeof line) line[n++] = b[i];
				else skip = 1;
			}
		}
		if (p[0].revents) {
			uint8_t e[32]; rd(e, 32);
			int t = e[0] & 127, x = (int16_t)U16(e + 24), y = (int16_t)U16(e + 26), hit = -1;
			if (t == 0) fprintf(stderr, "androink-ui: X error %d for request %d\n", e[1], e[10]);
			if (t == 1) { uint32_t l = U32(e + 4) * 4; char s[64]; while (l) { uint32_t k = l < 64 ? l : 64; rd(s, k); l -= k; } }
			/* only while starting: later the screensaver may cover the window, and should */
			if (t == 15) covered = e[8] == 2 && time(NULL) - born < 30;
			if (t == 12 && U16(e + 16) == 0) put(0, 0, W, H);
			if (t != 4 && t != 5) continue;
			for (int i = 0; i < cur.nb; i++) if (x >= cur.b[i].x && x < cur.b[i].x + cur.b[i].w && y >= cur.b[i].y && y < cur.b[i].y + cur.b[i].h) hit = i;
			if (t == 4 && e[1] == 1 && hit >= 0) { down = hit; button(hit, 1); put(cur.b[hit].x, cur.b[hit].y, cur.b[hit].w, cur.b[hit].h); }
			if (t == 5 && e[1] == 1 && down >= 0) {
				if (down < cur.nb) { button(down, 0); put(cur.b[down].x, cur.b[down].y, cur.b[down].w, cur.b[down].h); }
				if (hit == down) { printf("%s\n", cur.b[hit].key); fflush(stdout); cur.nb = 0; }	/* one tap, one answer */
				down = -1;
			}
		}
	}
}
