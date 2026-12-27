/*
 * pw5-eink-bridge for Android 8.1: shows Android's framebuffer (/dev/fb1, 32bpp) on the
 * Paperwhite 5 panel (/dev/fb0, 8bpp, hwtcon_v2) with as few and as small refreshes as possible.
 *
 * The screen is handled in 32x32 tiles. Three copies are kept: src_copy (last Android frame
 * read), want (that frame in 16 greys) and shown (what the panel was last told to draw). A tile
 * is dirty only while want != shown, so a change that is undone in time never reaches the panel.
 *
 *   - Changes are held for a moment until the app has finished drawing.
 *   - Dirty tiles are grouped into separate rectangles; two far apart changes stay two small ones.
 *   - A rectangle is never sent while the panel still draws an overlapping one. The driver would
 *     redraw the odd shaped overlap with a flashing waveform (its "collision" task).
 *   - Small changes use GL16 partial: only pixels that differ are driven.
 *   - Large ones use REGAL (GLR16), which cleans old traces without a black flash. The driver
 *     needs update mode FULL for it, which also drives unchanged grey pixels, so it is used only
 *     when there are few of those.
 *   - A real GC16 flash happens at start, after a video, and once every --flash-pages page changes.
 */

#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <linux/fb.h>
#include <linux/ioctl.h>
#include <linux/types.h>
#include <pthread.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>

/* --- Exact ABI from kernel/include/linux/hwtcon_ioctl_cmd.h --- */
#define TEMP_USE_AMBIENT         0x1000
#define UPDATE_MODE_PARTIAL      0x0
#define UPDATE_MODE_FULL         0x1

enum WAVEFORM_MODE_ENUM {
	WAVEFORM_MODE_INIT         = 0,
	WAVEFORM_MODE_DU           = 1,
	WAVEFORM_MODE_GC16         = 2,
	WAVEFORM_MODE_GL16         = 3,
	WAVEFORM_MODE_GLR16        = 4,
	WAVEFORM_MODE_GLD16        = 5,
	WAVEFORM_MODE_A2           = 6,
	WAVEFORM_MODE_DU4          = 7,
	WAVEFORM_MODE_GCK16        = 8,
	WAVEFORM_MODE_GLKW16       = 9,
	WAVEFORM_MODE_GC16_PARTIAL = 10,
	WAVEFORM_MODE_AUTO         = 257,
};

enum mxcfb_dithering_mode {
	EPDC_FLAG_USE_DITHERING_PASSTHROUGH = 0x0,
	EPDC_FLAG_USE_DITHERING_FLOYD_STEINBERG,
	EPDC_FLAG_USE_DITHERING_ATKINSON,
	EPDC_FLAG_USE_DITHERING_ORDERED,
	EPDC_FLAG_USE_DITHERING_QUANT_ONLY,
};

struct mxcfb_swipe_data {
	__u32 direction;
	__u32 steps;
};

struct mxcfb_rect {
	__u32 top;
	__u32 left;
	__u32 width;
	__u32 height;
};

struct mxcfb_alt_buffer_data {
	__u32 phys_addr;
	__u32 width;
	__u32 height;
	struct mxcfb_rect alt_update_region;
};

struct mxcfb_update_data {
	struct mxcfb_rect update_region;
	__u32 waveform_mode;
	__u32 update_mode;
	__u32 update_marker;
	int temp;
	unsigned int flags;
	int dither_mode;
	int quant_bit;
	struct mxcfb_alt_buffer_data alt_buffer_data;
	struct mxcfb_swipe_data swipe_data;
	/* Lab126 backward-compatibility fields */
	__u32 hist_bw_waveform_mode;
	__u32 hist_gray_waveform_mode;
	__u32 ts_pxp;
	__u32 ts_epdc;
};

struct mxcfb_update_marker_data {
	__u32 update_marker;
	__u32 collision_test;
};

#define HWTCON_IOCTL_MAGIC_NUMBER 'F'
#define MXCFB_SEND_UPDATE _IOW(HWTCON_IOCTL_MAGIC_NUMBER, 0x2E, struct mxcfb_update_data)
#define MXCFB_WAIT_FOR_UPDATE_COMPLETE _IOWR(HWTCON_IOCTL_MAGIC_NUMBER, 0x2F, struct mxcfb_update_marker_data)

#define TILE 32
#define MAX_TX 64
#define MAX_TY 80
#define TICK_MS 30
#define SETTLE_MS 70        /* the app is done when nothing changed for this long... */
#define HOLD_MS 220         /* ...but never hold a change back longer than this */
#define SAMPLE_TICKS 4      /* without a page flip, sample some rows every this many ticks */
#define IDLE_STEP 16
#define MAX_FLIGHT 8
#define NEAR_WHITE 245
#define NEAR_BLACK 8
#define CLEAN_DRAWS 6       /* partial draws on a tile before it is cleaned with REGAL... */
#define CLEAN_IDLE_MS 4000  /* ...once the whole screen has been still for this long */

/* Video: a large area that really keeps moving, not an app opening in a few steps */
#define GAP_MS 400
#define ENTER_MS 1800
#define ENTER_FRAMES 10
#define EXIT_MS 1200

struct rect { int x0, y0, x1, y1; };   /* x1, y1 exclusive */

static volatile sig_atomic_t g_running = 1;
static int g_fb, g_log;
static int W, H, TW, TH;
static uint32_t g_dstride, g_sstride;
static uint8_t *g_fbmem, *g_want, *g_shown, *g_copy;

static uint8_t dirty[MAX_TY][MAX_TX], draws[MAX_TY][MAX_TX];

static struct {
	int enabled, active, entered_tiles, frames;
	struct rect r;
	int64_t now, start, quiet_since;
	int64_t since[MAX_TY][MAX_TX], last[MAX_TY][MAX_TX];
	uint16_t count[MAX_TY][MAX_TX];
	uint8_t thr[8][MAX_TX * TILE];
	uint8_t line[MAX_TX * TILE];
} vid;

static void handle_sig(int sig)
{
	(void)sig;
	g_running = 0;
}

static int64_t now_ms(void)
{
	struct timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (int64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

static int overlap(const struct rect *a, const struct rect *b)
{
	return a->x0 < b->x1 && b->x0 < a->x1 && a->y0 < b->y1 && b->y0 < a->y1;
}

static int rect_area(const struct rect *a)
{
	return (a->x1 - a->x0) * (a->y1 - a->y0);
}

static struct rect rect_union(const struct rect *a, const struct rect *b)
{
	struct rect u = {
		a->x0 < b->x0 ? a->x0 : b->x0, a->y0 < b->y0 ? a->y0 : b->y0,
		a->x1 > b->x1 ? a->x1 : b->x1, a->y1 > b->y1 ? a->y1 : b->y1 };
	return u;
}

/* --- Updates the panel is drawing right now. A thread waits for each one to finish. --- */

static struct {
	pthread_mutex_t lock;
	pthread_cond_t cond;
	int n;
	struct { struct rect r; uint32_t marker; int64_t t0; } q[MAX_FLIGHT];
} fl = { .lock = PTHREAD_MUTEX_INITIALIZER, .cond = PTHREAD_COND_INITIALIZER };

static void *flight_thread(void *arg)
{
	(void)arg;
	pthread_mutex_lock(&fl.lock);
	for (;;) {
		while (fl.n == 0)
			pthread_cond_wait(&fl.cond, &fl.lock);
		struct mxcfb_update_marker_data mk = { fl.q[0].marker, 0 };
		int64_t t0 = fl.q[0].t0;
		pthread_mutex_unlock(&fl.lock);
		int rc = ioctl(g_fb, MXCFB_WAIT_FOR_UPDATE_COMPLETE, &mk);
		/* If the wait fails, still allow the time a grey update takes */
		int64_t left = rc < 0 ? 600 - (now_ms() - t0) : 0;
		if (left > 0)
			usleep((useconds_t)left * 1000);
		if (g_log)
			fprintf(stderr, "D %lld #%u %lld ms\n", (long long)now_ms(), mk.update_marker,
			        (long long)(now_ms() - t0));
		pthread_mutex_lock(&fl.lock);
		fl.n--;
		memmove(&fl.q[0], &fl.q[1], (size_t)fl.n * sizeof(fl.q[0]));
		pthread_cond_broadcast(&fl.cond);
	}
	return NULL;
}

static int flight_blocks(const struct rect *r)
{
	pthread_mutex_lock(&fl.lock);
	int hit = fl.n == MAX_FLIGHT;
	for (int i = 0; i < fl.n && !hit; i++)
		hit = overlap(r, &fl.q[i].r);
	pthread_mutex_unlock(&fl.lock);
	return hit;
}

static void flight_drain(void)
{
	pthread_mutex_lock(&fl.lock);
	while (fl.n > 0)
		pthread_cond_wait(&fl.cond, &fl.lock);
	pthread_mutex_unlock(&fl.lock);
}

static const char *wf_name(uint32_t wf)
{
	switch (wf) {
	case WAVEFORM_MODE_DU:    return "DU";
	case WAVEFORM_MODE_GC16:  return "GC16";
	case WAVEFORM_MODE_GL16:  return "GL16";
	case WAVEFORM_MODE_GLR16: return "REGAL";
	case WAVEFORM_MODE_A2:    return "A2";
	}
	return "?";
}

/* The caller has checked that nothing in flight overlaps r. */
static void send_update(struct rect r, uint32_t waveform, uint32_t mode, const char *why, int changed)
{
	static uint32_t marker = 0x5000;
	struct mxcfb_update_data upd;
	memset(&upd, 0, sizeof(upd));
	upd.update_region.left   = (uint32_t)r.x0;
	upd.update_region.top    = (uint32_t)r.y0;
	upd.update_region.width  = (uint32_t)(r.x1 - r.x0);
	upd.update_region.height = (uint32_t)(r.y1 - r.y0);
	upd.waveform_mode        = waveform;
	upd.update_mode          = mode;
	upd.update_marker        = ++marker;
	upd.temp                 = TEMP_USE_AMBIENT;
	upd.hist_bw_waveform_mode   = waveform == WAVEFORM_MODE_GLR16 ? waveform : WAVEFORM_MODE_DU;
	upd.hist_gray_waveform_mode = waveform == WAVEFORM_MODE_GLR16 ? waveform : WAVEFORM_MODE_GL16;
	if (g_log)
		fprintf(stderr, "U %lld #%u %d %d %d %d %s %s %s changed=%d\n", (long long)now_ms(), marker,
		        r.x0, r.y0, r.x1 - r.x0, r.y1 - r.y0, wf_name(waveform),
		        mode == UPDATE_MODE_FULL ? "full" : "partial", why, changed);
	if (ioctl(g_fb, MXCFB_SEND_UPDATE, &upd) < 0) {
		fprintf(stderr, "pw5-eink-bridge: MXCFB_SEND_UPDATE failed (%dx%d+%d+%d wf=%u): %s\n",
		        r.x1 - r.x0, r.y1 - r.y0, r.x0, r.y0, waveform, strerror(errno));
		return;
	}
	pthread_mutex_lock(&fl.lock);
	while (fl.n == MAX_FLIGHT)
		pthread_cond_wait(&fl.cond, &fl.lock);
	fl.q[fl.n].r = r;
	fl.q[fl.n].marker = marker;
	fl.q[fl.n].t0 = now_ms();
	fl.n++;
	pthread_cond_broadcast(&fl.cond);
	pthread_mutex_unlock(&fl.lock);
}

/* --- Conversion --- */

static const uint8_t bayer4x4[4][4] = {
	{  0,  8,  2, 10 },
	{ 12,  4, 14,  6 },
	{  3, 11,  1,  9 },
	{ 15,  7, 13,  5 },
};

static struct rect tile_rect(int tx, int ty)
{
	struct rect r = { tx * TILE, ty * TILE, (tx + 1) * TILE, (ty + 1) * TILE };
	if (r.x1 > W) r.x1 = W;
	if (r.y1 > H) r.y1 = H;
	return r;
}

static int in_video(int tx, int ty)
{
	struct rect r = tile_rect(tx, ty);
	return vid.active && overlap(&r, &vid.r);
}

static void tile_moved(int tx, int ty)
{
	if (vid.last[ty][tx] == vid.now)
		return;
	if (vid.now - vid.last[ty][tx] > GAP_MS) {
		vid.since[ty][tx] = vid.now;
		vid.count[ty][tx] = 0;
	}
	vid.last[ty][tx] = vid.now;
	if (vid.count[ty][tx] < 0xFFFF)
		vid.count[ty][tx]++;
}

/* One row segment to greys: 16 levels, 4x4 ordered dither; pure black and white stay clean */
static void grey_line(const uint8_t *restrict s, uint8_t *restrict d, int x0, int n, int y, int dither)
{
	uint8_t th[4];
	for (int i = 0; i < 4; i++)
		th[i] = dither ? bayer4x4[y & 3][(x0 + i) & 3] : 8;
	for (int i = 0; i < n; i++) {
		uint32_t l = (77u * s[i * 4] + 150u * s[i * 4 + 1] + 29u * s[i * 4 + 2]) >> 8;
		/* App backgrounds like #FAFAFA are meant as white: no dots, and REGAL needs real white */
		l = l >= NEAR_WHITE ? 15 : l <= NEAR_BLACK ? 0 : (l + th[i & 3]) / 17;
		d[i] = (uint8_t)((l > 15 ? 15 : l) * 17);
	}
}

/* Read the current Android frame. Only tiles whose source changed are converted; each of them is
 * then compared with what the panel shows. Returns 1 if any tile outside the video changed. */
static int read_frame(const uint8_t *src, int all, int dither)
{
	int any = 0;
	for (int ty = 0; ty < TH; ty++) {
		uint8_t hit[MAX_TX] = { 0 };
		int row_hit = 0, y1 = (ty + 1) * TILE < H ? (ty + 1) * TILE : H;
		for (int y = ty * TILE; y < y1; y++) {
			const uint8_t *s = src + (size_t)y * g_sstride;
			uint8_t *c = g_copy + (size_t)y * g_sstride;
			if (!all && memcmp(s, c, (size_t)W * 4) == 0)
				continue;
			for (int tx = 0; tx < TW; tx++) {
				int x = tx * TILE, n = W - x < TILE ? W - x : TILE;
				if (!all && memcmp(s + x * 4, c + x * 4, (size_t)n * 4) == 0)
					continue;
				if (in_video(tx, ty))       /* video_draw() handles these */
					continue;
				/* Convert from the copy: a row changing right now is caught next time */
				memcpy(c + x * 4, s + x * 4, (size_t)n * 4);
				grey_line(c + x * 4, g_want + (size_t)y * g_dstride + x, x, n, y, dither);
				hit[tx] = 1;
				row_hit = 1;
			}
		}
		for (int tx = 0; row_hit && tx < TW; tx++) {
			if (!hit[tx])
				continue;
			int x = tx * TILE, n = W - x < TILE ? W - x : TILE;
			tile_moved(tx, ty);
			dirty[ty][tx] = 0;
			for (int y = ty * TILE; y < y1 && !dirty[ty][tx]; y++)
				dirty[ty][tx] = memcmp(g_want + (size_t)y * g_dstride + x,
				                       g_shown + (size_t)y * g_dstride + x, (size_t)n) != 0;
			any = 1;
		}
	}
	return any;
}

static int rows_differ(const uint8_t *src, int phase)
{
	for (int y = phase; y < H; y += IDLE_STEP) {
		if (vid.active && y >= vid.r.y0 && y < vid.r.y1)
			continue;
		if (memcmp(src + (size_t)y * g_sstride, g_copy + (size_t)y * g_sstride, (size_t)W * 4) != 0)
			return 1;
	}
	return 0;
}

/* --- Grouping and drawing --- */

/* Connected groups of marked tiles (one clean tile between them still connects) as pixel
 * rectangles, merged where one update is about as small as two. */
static int group_tiles(uint8_t m[MAX_TY][MAX_TX], struct rect *out, int max)
{
	static uint8_t left[MAX_TY][MAX_TX];
	static struct { uint8_t x, y; } stack[MAX_TX * MAX_TY];
	struct rect r[64];
	int n = 0;
	memcpy(left, m, sizeof(left));
	for (int y = 0; y < TH; y++)
		for (int x = 0; x < TW; x++) {
			if (!left[y][x])
				continue;
			struct rect b = { x, y, x + 1, y + 1 };
			int sp = 0;
			left[y][x] = 0;
			stack[sp].x = (uint8_t)x; stack[sp++].y = (uint8_t)y;
			while (sp > 0) {
				int cx = stack[--sp].x, cy = stack[sp].y;
				struct rect c = { cx, cy, cx + 1, cy + 1 };
				b = rect_union(&b, &c);
				for (int ny = cy - 2; ny <= cy + 2; ny++)
					for (int nx = cx - 2; nx <= cx + 2; nx++)
						if (nx >= 0 && ny >= 0 && nx < TW && ny < TH && left[ny][nx]) {
							left[ny][nx] = 0;
							stack[sp].x = (uint8_t)nx; stack[sp++].y = (uint8_t)ny;
						}
			}
			if (n == 64)
				r[63] = rect_union(&r[63], &b);
			else
				r[n++] = b;
		}
	for (int again = 1; again; ) {
		again = 0;
		int bi = -1, bj = -1, best = 0;
		for (int i = 0; i < n && !again; i++)
			for (int j = i + 1; j < n; j++) {
				struct rect u = rect_union(&r[i], &r[j]);
				int sum = rect_area(&r[i]) + rect_area(&r[j]);
				if (overlap(&r[i], &r[j]) || rect_area(&u) * 4 <= sum * 5) {
					r[i] = u;
					r[j] = r[--n];
					again = 1;
					break;
				}
				int waste = rect_area(&u) - sum;
				if (bi < 0 || waste < best) { best = waste; bi = i; bj = j; }
			}
		if (!again && n > max) {
			r[bi] = rect_union(&r[bi], &r[bj]);
			r[bj] = r[--n];
			again = 1;
		}
	}
	for (int i = 0; i < n; i++) {
		struct rect a = tile_rect(r[i].x0, r[i].y0), b = tile_rect(r[i].x1 - 1, r[i].y1 - 1);
		out[i] = rect_union(&a, &b);
	}
	return n;
}

/* Copy a rectangle from want to the panel's framebuffer. Counts the changed pixels and the ones
 * that stay the same without being white: a FULL update would visibly drive those for nothing. */
static void put_rect(const struct rect *r, int *changed, int *still)
{
	int same = 0, white = 0;
	size_t n = (size_t)(r->x1 - r->x0);
	for (int y = r->y0; y < r->y1; y++) {
		size_t off = (size_t)y * g_dstride + (size_t)r->x0;
		const uint8_t *w = g_want + off;
		uint8_t *s = g_shown + off;
		int a = 0, b = 0;
		for (size_t i = 0; i < n; i++) {
			int eq = w[i] == s[i];
			a += eq;
			b += eq & (w[i] == 0xFF);
		}
		same += a;
		white += b;
		if ((size_t)a != n) {
			memcpy(g_fbmem + off, w, n);
			memcpy(s, w, n);
		}
	}
	*changed = rect_area(r) - same;
	*still = same - white;
}

static void mark_drawn(const struct rect *r, int clean)
{
	for (int ty = r->y0 / TILE; ty * TILE < r->y1; ty++)
		for (int tx = r->x0 / TILE; tx * TILE < r->x1; tx++) {
			if (clean)
				draws[ty][tx] = 0;
			else if (dirty[ty][tx] && draws[ty][tx] < 255)
				draws[ty][tx]++;
			dirty[ty][tx] = 0;
		}
}

/* Rectangles must not reach into the playing video */
static int hits_video(const struct rect *r)
{
	return vid.active && overlap(r, &vid.r);
}

static void draw_dirty(int flash_pages)
{
	static int pages;
	struct rect r[MAX_FLIGHT - 2];
	int n = group_tiles(dirty, r, MAX_FLIGHT - 2);
	for (int i = 0; i < n; i++) {
		if (flight_blocks(&r[i]))
			continue;       /* keep collecting; it goes out when the panel is done there */
		if (hits_video(&r[i])) {
			/* Rare: changes around the video on several sides. Draw each tile row alone. */
			for (int ty = r[i].y0 / TILE; ty * TILE < r[i].y1; ty++)
				for (int tx = r[i].x0 / TILE; tx * TILE < r[i].x1; tx++) {
					int e = tx, c, s;
					while (e * TILE < r[i].x1 && dirty[ty][e] && !in_video(e, ty))
						e++;
					if (e == tx)
						continue;
					struct rect a = tile_rect(tx, ty), b = tile_rect(e - 1, ty);
					a = rect_union(&a, &b);
					tx = e;
					if (flight_blocks(&a))
						continue;
					put_rect(&a, &c, &s);
					mark_drawn(&a, 0);
					send_update(a, WAVEFORM_MODE_GL16, UPDATE_MODE_PARTIAL, "beside-video", c);
				}
			continue;
		}
		int changed, still, area = rect_area(&r[i]);
		put_rect(&r[i], &changed, &still);
		int page = changed * 4 > W * H;         /* a quarter of all pixels: a new page */
		int large = area * 12 > W * H;
		if (page && flash_pages > 0 && ++pages >= flash_pages) {
			pages = 0;
			mark_drawn(&r[i], 1);
			send_update(r[i], WAVEFORM_MODE_GC16, UPDATE_MODE_FULL, "flash-pages", changed);
		} else if (large && still * 12 < area) {
			mark_drawn(&r[i], 1);
			send_update(r[i], WAVEFORM_MODE_GLR16, UPDATE_MODE_FULL, "large", changed);
		} else {
			mark_drawn(&r[i], 0);
			send_update(r[i], WAVEFORM_MODE_GL16, UPDATE_MODE_PARTIAL, "change", changed);
		}
	}
}

/* Screen is still: remove the traces many partial draws left, with REGAL, only on those tiles.
 * REGAL works on white; a tile that is mostly dark would blink, so those wait for a page change. */
static void clean_worn(void)
{
	static uint8_t worn[MAX_TY][MAX_TX];
	int any = 0;
	for (int ty = 0; ty < TH; ty++)
		for (int tx = 0; tx < TW; tx++) {
			worn[ty][tx] = 0;
			if (draws[ty][tx] < CLEAN_DRAWS || in_video(tx, ty))
				continue;
			struct rect t = tile_rect(tx, ty);
			int white = 0;
			for (int y = t.y0; y < t.y1; y++)
				for (int x = t.x0; x < t.x1; x++)
					white += g_shown[(size_t)y * g_dstride + (size_t)x] == 0xFF;
			draws[ty][tx] = 0;
			if (white * 3 >= rect_area(&t) * 2)
				any = worn[ty][tx] = 1;
		}
	if (!any)
		return;
	struct rect r[MAX_FLIGHT - 2];
	int n = group_tiles(worn, r, MAX_FLIGHT - 2);
	for (int i = 0; i < n; i++)
		if (!flight_blocks(&r[i]) && !hits_video(&r[i]))
			send_update(r[i], WAVEFORM_MODE_GLR16, UPDATE_MODE_FULL, "clean", 0);
}

/* --- Video: pure black and white with the panel's fast A2 waveform, paced by the panel --- */

static void video_init(void)
{
	static const uint8_t b8[8][8] = {
		{  0, 32,  8, 40,  2, 34, 10, 42 }, { 48, 16, 56, 24, 50, 18, 58, 26 },
		{ 12, 44,  4, 36, 14, 46,  6, 38 }, { 60, 28, 52, 20, 62, 30, 54, 22 },
		{  3, 35, 11, 43,  1, 33,  9, 41 }, { 51, 19, 59, 27, 49, 17, 57, 25 },
		{ 15, 47,  7, 39, 13, 45,  5, 37 }, { 63, 31, 55, 23, 61, 29, 53, 21 },
	};
	for (int y = 0; y < 8; y++)
		for (int x = 0; x < MAX_TX * TILE; x++)
			vid.thr[y][x] = (uint8_t)(b8[y][x & 7] * 4 + 2);
}

/* One RGBA row to black/white. Half-way gamma: plain thresholds look washed out on E-Ink. */
static void video_line(const uint8_t *restrict src, const uint8_t *restrict thr,
                       uint8_t *restrict out, int n)
{
	for (int i = 0; i < n; i++) {
		uint16_t l = (uint16_t)((77 * src[i * 4] + 150 * src[i * 4 + 1] + 29 * src[i * 4 + 2]) >> 8);
		l = (uint16_t)((l + ((uint16_t)(l * l) >> 8)) >> 1);
		out[i] = l > thr[i] ? 0xFF : 0x00;
	}
}

/* Draw the video rectangle; returns 1 and the changed area in *d if anything changed. */
static int video_draw(const uint8_t *src, struct rect *d)
{
	const struct rect *v = &vid.r;
	int any = 0;
	*d = (struct rect){ v->x1, v->y1, v->x0, v->y0 };
	for (int y = v->y0; y < v->y1; y++) {
		size_t row = (size_t)y * g_dstride;
		video_line(src + (size_t)y * g_sstride + (size_t)v->x0 * 4, vid.thr[y & 7] + v->x0,
		           vid.line, v->x1 - v->x0);
		for (int x = v->x0; x < v->x1; x += TILE) {
			int n = v->x1 - x < TILE ? v->x1 - x : TILE;
			const uint8_t *l = vid.line + (x - v->x0);
			if (memcmp(l, g_shown + row + x, (size_t)n) == 0)
				continue;
			memcpy(g_fbmem + row + x, l, (size_t)n);
			memcpy(g_shown + row + x, l, (size_t)n);
			tile_moved(x / TILE, y / TILE);
			struct rect p = { x, y, x + n, y + 1 };
			*d = any ? rect_union(d, &p) : p;
			any = 1;
		}
	}
	return any;
}

/* Look at the tiles: 1 = video started or its rectangle grew, -1 = it stopped, 0 = no change */
static int video_track(void)
{
	int hot = 0, moving = 0;
	struct rect b = { TW, TH, 0, 0 };
	for (int y = 0; y < TH; y++)
		for (int x = 0; x < TW; x++) {
			if (vid.last[y][x] == 0 || vid.now - vid.last[y][x] > GAP_MS)
				continue;
			moving++;
			if (vid.last[y][x] - vid.since[y][x] < ENTER_MS || vid.count[y][x] < ENTER_FRAMES)
				continue;
			hot++;
			struct rect t = { x, y, x + 1, y + 1 };
			b = rect_union(&b, &t);
		}
	if (vid.active) {
		if (moving >= vid.entered_tiles / 8 && moving >= 4)
			vid.quiet_since = vid.now;
		else if (vid.now - vid.quiet_since > EXIT_MS) {
			vid.active = 0;
			memset(vid.last, 0, sizeof(vid.last));
			return -1;
		}
	}
	/* Big enough (4% of the screen) and dense enough to be a picture, not a few spinners */
	if (hot * 25 < TW * TH || hot * 10 < rect_area(&b) * 3)
		return 0;
	if ((b.x1 - b.x0) * 10 > TW * 7) { b.x0 = 0; b.x1 = TW; }
	struct rect p0 = tile_rect(b.x0, b.y0), p1 = tile_rect(b.x1 - 1, b.y1 - 1);
	struct rect p = rect_union(&p0, &p1);
	if (vid.active) {
		p = rect_union(&p, &vid.r);
		if (memcmp(&p, &vid.r, sizeof(p)) == 0)
			return 0;
	} else {
		vid.start = vid.now;
		vid.frames = 0;
	}
	vid.r = p;
	vid.active = 1;
	vid.entered_tiles = hot;
	vid.quiet_since = vid.now;
	for (int ty = p.y0 / TILE; ty * TILE < p.y1; ty++)
		for (int tx = p.x0 / TILE; tx * TILE < p.x1; tx++)
			dirty[ty][tx] = 0;
	return 1;
}

static void usage(const char *prog)
{
	fprintf(stderr,
		"Usage: %s --src /dev/fb1 [options]\n"
		"  --fb <path>        Panel framebuffer (default /dev/fb0)\n"
		"  --print-res        Print '<xres> <yres>' of --fb and exit\n"
		"  --src <path>       Android's framebuffer device (32bpp, same size)\n"
		"  --src-hz <N>       Refresh rate it reports; set before SurfaceFlinger starts\n"
		"  --dither           4x4 ordered dither to the panel's 16 greys\n"
		"  --video            Fast black/white (A2) updates for areas in constant motion\n"
		"  --flash-pages <N>  One cleaning flash every N page changes (default 40, 0 = never)\n"
		"  --log              Print every refresh: U time #id x y w h waveform mode reason, D = done\n",
		prog);
}

int main(int argc, char **argv)
{
	const char *fb_path = "/dev/fb0", *src_path = NULL;
	int src_hz = 0, flash_pages = 40, dither = 0, print_res = 0;

	for (int i = 1; i < argc; i++) {
		if (!strcmp(argv[i], "--fb") && i + 1 < argc) fb_path = argv[++i];
		else if (!strcmp(argv[i], "--print-res")) print_res = 1;
		else if (!strcmp(argv[i], "--mode") && i + 1 < argc && !strcmp(argv[i + 1], "convert")) i++;
		else if (!strcmp(argv[i], "--src") && i + 1 < argc) src_path = argv[++i];
		else if (!strcmp(argv[i], "--src-hz") && i + 1 < argc) src_hz = atoi(argv[++i]);
		else if (!strcmp(argv[i], "--flash-pages") && i + 1 < argc) flash_pages = atoi(argv[++i]);
		else if (!strcmp(argv[i], "--dither")) dither = 1;
		else if (!strcmp(argv[i], "--video")) vid.enabled = 1;
		else if (!strcmp(argv[i], "--log")) g_log = 1;
		else { usage(argv[0]); return 1; }
	}

	struct fb_fix_screeninfo fix, sfix;
	struct fb_var_screeninfo var, svar;
	g_fb = open(fb_path, print_res ? O_RDONLY : O_RDWR);
	if (g_fb < 0 || ioctl(g_fb, FBIOGET_FSCREENINFO, &fix) < 0 ||
	    ioctl(g_fb, FBIOGET_VSCREENINFO, &var) < 0) {
		fprintf(stderr, "pw5-eink-bridge: %s: %s\n", fb_path, strerror(errno));
		return 1;
	}
	if (print_res) {
		printf("%u %u\n", var.xres, var.yres);
		return 0;
	}
	if (!src_path) {
		usage(argv[0]);
		return 1;
	}
	int sfd = open(src_path, O_RDONLY);
	if (sfd < 0 || ioctl(sfd, FBIOGET_FSCREENINFO, &sfix) < 0 ||
	    ioctl(sfd, FBIOGET_VSCREENINFO, &svar) < 0) {
		fprintf(stderr, "pw5-eink-bridge: %s: %s\n", src_path, strerror(errno));
		return 1;
	}
	if (var.bits_per_pixel != 8 || svar.bits_per_pixel != 32 || var.xres != svar.xres ||
	    var.yres != svar.yres || var.xres > MAX_TX * TILE || var.yres > MAX_TY * TILE) {
		fprintf(stderr, "pw5-eink-bridge: unsupported: %ux%u %ubpp <- %ux%u %ubpp\n", var.xres,
		        var.yres, var.bits_per_pixel, svar.xres, svar.yres, svar.bits_per_pixel);
		return 1;
	}
	if (src_hz > 0) {
		/* Composing more frames than the panel can show only burns CPU */
		struct fb_var_screeninfo v = svar;
		uint64_t px = (uint64_t)(v.xres + v.left_margin + v.right_margin) *
		              (v.yres + v.upper_margin + v.lower_margin);
		v.pixclock = (uint32_t)(1000000000000ULL / (px * (uint64_t)src_hz));
		if (ioctl(sfd, FBIOPUT_VSCREENINFO, &v) < 0 || ioctl(sfd, FBIOGET_VSCREENINFO, &svar) < 0)
			fprintf(stderr, "pw5-eink-bridge: --src-hz: %s\n", strerror(errno));
	}

	W = (int)var.xres;
	H = (int)var.yres;
	TW = (W + TILE - 1) / TILE;
	TH = (H + TILE - 1) / TILE;
	g_dstride = fix.line_length;
	g_sstride = sfix.line_length;
	size_t frame = (size_t)g_dstride * (size_t)H, sframe = (size_t)g_sstride * (size_t)H;
	g_fbmem = mmap(NULL, fix.smem_len, PROT_READ | PROT_WRITE, MAP_SHARED, g_fb, 0);
	uint8_t *smem = mmap(NULL, sfix.smem_len, PROT_READ, MAP_SHARED, sfd, 0);
	g_want = calloc(1, frame);
	g_shown = calloc(1, frame);
	g_copy = malloc(sframe);
	if (g_fbmem == MAP_FAILED || smem == MAP_FAILED || !g_want || !g_shown || !g_copy) {
		fprintf(stderr, "pw5-eink-bridge: memory: %s\n", strerror(errno));
		return 1;
	}
	fprintf(stderr, "pw5-eink-bridge: %s %ux%u <- %s '%s' pixclock=%u\n", fb_path, var.xres, var.yres,
	        src_path, sfix.id, svar.pixclock);

	signal(SIGINT, handle_sig);
	signal(SIGTERM, handle_sig);
	if (vid.enabled)
		video_init();
	pthread_t th;
	if (pthread_create(&th, NULL, flight_thread, NULL) != 0) {
		fprintf(stderr, "pw5-eink-bridge: thread: %s\n", strerror(errno));
		return 1;
	}

	const struct rect screen = { 0, 0, W, H };
	int first = 1, torn = 0, ticks = 0, phase = 0;
	uint32_t seen = 0;
	int64_t t_first = 0, t_last = 0;    /* oldest change not drawn yet, newest change */

	while (g_running) {
		size_t off = 0;
		if (ioctl(sfd, FBIOGET_VSCREENINFO, &svar) == 0)
			off = (size_t)svar.yoffset * g_sstride;
		if (off + sframe > sfix.smem_len)
			off = 0;
		const uint8_t *src = smem + off;
		int flipped = svar.yoffset != seen;
		vid.now = now_ms();

		int vc = vid.enabled && !first ? video_track() : 0;
		if (vc < 0) {
			/* Motion stopped: one clean grey redraw of that area. A2 leaves strong traces. */
			struct rect v = vid.r;
			int c, s;
			fprintf(stderr, "pw5-eink-bridge: video off, %d frames in %lld ms\n", vid.frames,
			        (long long)(vid.now - vid.start));
			flight_drain();
			for (int y = v.y0; y < v.y1; y++)       /* read all of it again */
				for (int x = v.x0; x < v.x1; x += TILE)
					g_copy[(size_t)y * g_sstride + (size_t)x * 4] =
						(uint8_t)~src[(size_t)y * g_sstride + (size_t)x * 4];
			read_frame(src, 0, dither);
			memset(vid.last, 0, sizeof(vid.last));
			put_rect(&v, &c, &s);
			mark_drawn(&v, 1);
			send_update(v, WAVEFORM_MODE_GC16, UPDATE_MODE_FULL, "video-end", c);
		} else if (vc > 0) {
			fprintf(stderr, "pw5-eink-bridge: video on, %dx%d+%d+%d\n", vid.r.x1 - vid.r.x0,
			        vid.r.y1 - vid.r.y0, vid.r.x0, vid.r.y0);
		}
		if (vid.active && (vc > 0 || flipped)) {
			/* A2 only moves between black and white; DU gets there from any grey. Waiting for
			 * each update keeps the panel's queue empty and sets the frame rate. */
			struct rect d;
			flight_drain();
			if (video_draw(src, &d)) {
				int64_t t0 = now_ms();
				send_update(d, vc > 0 ? WAVEFORM_MODE_DU : WAVEFORM_MODE_A2,
				            UPDATE_MODE_PARTIAL, "video", 0);
				vid.frames++;
				flight_drain();
				if (now_ms() - t0 < 50)
					usleep(80000);
			}
		}

		/* SurfaceFlinger flips pages for each new frame. Without a flip only some rows are
		 * sampled now and then (all of them over time) instead of reading 8 MB. */
		int look = first || flipped || torn;
		if (!look && ++ticks >= SAMPLE_TICKS) {
			ticks = 0;
			phase = (phase + 5) % IDLE_STEP;
			look = rows_differ(src, phase);
		}
		if (look) {
			seen = svar.yoffset;
			int changed = read_frame(src, first, dither);
			/* Flipped while we read: this page may be half drawn, so read the new one too */
			torn = ioctl(sfd, FBIOGET_VSCREENINFO, &svar) == 0 && svar.yoffset != seen;
			if (changed) {
				t_last = now_ms();
				if (t_first == 0)
					t_first = t_last;
			}
		}
		if (first) {
			memcpy(g_fbmem, g_want, frame);
			memcpy(g_shown, g_want, frame);
			memset(dirty, 0, sizeof(dirty));
			send_update(screen, WAVEFORM_MODE_GC16, UPDATE_MODE_FULL, "start", W * H);
			first = 0;
			t_first = 0;
		}

		int64_t now = now_ms();
		if (memchr(dirty, 1, sizeof(dirty)) == NULL) {
			t_first = 0;
			if (t_last && now - t_last > CLEAN_IDLE_MS) {
				t_last = 0;
				clean_worn();
			}
		} else if (now - t_last >= SETTLE_MS || (now - t_first >= HOLD_MS && !torn) ||
		           now - t_first >= HOLD_MS * 3) {
			draw_dirty(flash_pages);
			if (memchr(dirty, 1, sizeof(dirty)) == NULL)
				t_first = 0;
		}
		usleep(vid.active ? 5000 : torn ? 5000 : TICK_MS * 1000);
	}

	fprintf(stderr, "pw5-eink-bridge: shutting down\n");
	flight_drain();
	return 0;
}
