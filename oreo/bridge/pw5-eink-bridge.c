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
 *
 * Fast mode (--kdc): areas in constant motion are handed to kindle-kdc (../../kdc), which draws
 * them in black and white dots at up to 30 frames per second. The rest of the screen stays grey.
 * While the file given with --fast-file exists, the whole screen is drawn that way. While the one
 * given with --fast-app-file exists (a video app is in front), motion is handed over sooner and
 * nothing is drawn with a waveform that blinks.
 *
 * Android has two pages and starts to draw over the old one as soon as it flips to the new one, so
 * whatever was read after a flip may be half drawn. Every tile row is checked for that.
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
#include <arm_neon.h>

#include "kdc.h"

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
#define BLANK_MS 30000                  /* at the start, a screen of one colour is not shown for this long */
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
#define MOVING_MS 3000      /* four large changes within this time: motion */
#define GAP_MS 600
#define ENTER_MS 1800
#define ENTER_FRAMES 6
#define EXIT_MS 1200
#define APP_ENTER_MS 350    /* the same while a video app is in front */
#define APP_ENTER_FRAMES 5
#define SCROLL_ENTER_MS 200 /* a quarter of the screen or more moves: someone scrolls, in any app */
#define SCROLL_ENTER_FRAMES 5
#define SCROLL_FPS 8        /* slower than this, single updates look better than black and white */
#define CLEAN_GAP_MS 1500   /* no two cleaning updates of a large area within this time */
#define SCROLL_EXIT_MS 450  /* scrolling ends at once, a video may stop for a moment */
#define SHRINK_MS 4000      /* the area gets smaller when most of it was still for this long */

struct rect { int x0, y0, x1, y1; };   /* x1, y1 exclusive */

static volatile sig_atomic_t g_running = 1;
static int g_fb, g_log, g_sfd = -1;
static const uint8_t *g_smem;
static size_t g_smem_len;
static uint32_t g_page;             /* yoffset of the page being read */
static int W, H, TW, TH;
static uint32_t g_dstride, g_sstride;
static uint8_t *g_fbmem, *g_want, *g_shown, *g_copy;

static uint8_t dirty[MAX_TY][MAX_TX], draws[MAX_TY][MAX_TX];

static struct {
	int enabled, active, entered_tiles, frames;
	int scroll;                     /* started as scrolling, not as a video */
	int app;                        /* a video app is in front */
	int shrunk;                     /* once per video, or a still picture would make it jump */
	int64_t wide;                   /* when the area last filled its rectangle */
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
	static uint32_t marker = 0x40000000;   /* kdc counts from 1 */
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

/* Did Android flip while a tile row was read? Then that row may be half drawn: *src becomes the new
 * page and the row has to be read again. The rows before it are fine, only older. */
static int page_gone(const uint8_t **src)
{
	struct fb_var_screeninfo v;
	if (g_sfd < 0 || ioctl(g_sfd, FBIOGET_VSCREENINFO, &v) < 0 || v.yoffset == g_page)
		return 0;
	size_t off = (size_t)v.yoffset * g_sstride;
	g_page = v.yoffset;
	*src = g_smem + (off + (size_t)g_sstride * (size_t)H > g_smem_len ? 0 : off);
	return 1;
}

/* Read the current Android frame. Only tiles whose source changed are converted; each of them is
 * then compared with what the panel shows. Returns 1 if any tile outside the video changed. */
static int read_frame(const uint8_t *src, int all, int dither)
{
	int any = 0;
	for (int ty = 0; ty < TH; ty++) {
		uint8_t hit[MAX_TX] = { 0 };
		int tries = 0;
	again:;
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
		if (page_gone(&src) && ++tries < 4)
			goto again;
		for (int tx = 0; tx < TW; tx++)
			row_hit |= hit[tx];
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
	static int64_t t_large[4];
	static int n_large;
	/* Large changes one after another are something moving (a video, scrolling), not pages. Full
	 * updates blink, so none of them until it is over; clean_worn() then removes the traces. */
	int moving = n_large >= 4 && now_ms() - t_large[n_large & 3] < MOVING_MS, counted = 0;
	static int64_t t_clean;
	moving |= vid.app || vid.active || now_ms() - t_clean < CLEAN_GAP_MS;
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
		if (large && !counted) {
			t_large[n_large++ & 3] = now_ms();
			counted = 1;
		}
		if (page && !moving && flash_pages > 0 && ++pages >= flash_pages) {
			pages = 0;
			mark_drawn(&r[i], 1);
			t_clean = now_ms();
			send_update(r[i], WAVEFORM_MODE_GC16, UPDATE_MODE_FULL, "flash-pages", changed);
		} else if (large && !moving && still * 12 < area) {
			mark_drawn(&r[i], 1);
			t_clean = now_ms();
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

static struct {
	int enabled, again;
	kdc_t *k;
	struct rect r;
	int64_t retry, last, cleaned;
	int64_t worn;                   /* tiles changed since the last clean */
	int white;                      /* greys from here on count as white */
	uint8_t *grey;                  /* the last frame given to kdc */
	int64_t spent;                  /* microseconds in fast_draw */
	int frames;
} fast;

/* Look at the tiles: 1 = video started or its rectangle grew, -1 = it stopped, 0 = no change */
static int video_track(void)
{
	int hot = 0, moving = 0, slow = 0;
	int wide = 0;
	for (int y = 0; y < TH; y++)
		for (int x = 0; x < TW; x++)
			wide += vid.last[y][x] && vid.now - vid.last[y][x] <= GAP_MS / 2;
	const int scroll = fast.enabled && wide * 4 >= TW * TH;
	const int enter_ms = scroll ? SCROLL_ENTER_MS : vid.app ? APP_ENTER_MS : ENTER_MS;
	const int enter_frames = scroll ? SCROLL_ENTER_FRAMES : vid.app ? APP_ENTER_FRAMES : ENTER_FRAMES;
	struct rect b = { TW, TH, 0, 0 }, m = { TW, TH, 0, 0 };
	for (int y = 0; y < TH; y++)
		for (int x = 0; x < TW; x++) {
			struct rect t = { x, y, x + 1, y + 1 };
			if (vid.last[y][x] && vid.now - vid.last[y][x] < SHRINK_MS && vid.count[y][x] >= enter_frames) {
				m = slow ? rect_union(&m, &t) : t;
				slow++;
			}
			if (vid.last[y][x] == 0 || vid.now - vid.last[y][x] > (vid.active && vid.scroll ? 200 : GAP_MS))
				continue;
			moving++;
			if (vid.last[y][x] - vid.since[y][x] < enter_ms || vid.count[y][x] < enter_frames)
				continue;
			if (scroll && !vid.active && (vid.count[y][x] - 1) * 1000 < SCROLL_FPS * (vid.last[y][x] - vid.since[y][x]))
				continue;
			hot++;
			b = rect_union(&b, &t);
		}
	if (vid.active) {
		if (moving >= vid.entered_tiles / 8 && moving >= 4)
			vid.quiet_since = vid.now;
		else if (vid.now - vid.quiet_since > (vid.scroll ? SCROLL_EXIT_MS : EXIT_MS)) {
			vid.active = vid.shrunk = 0;
			memset(vid.last, 0, sizeof(vid.last));
			return -1;
		}
	}
	if (vid.active && vid.now - vid.start > 5000)
		vid.scroll = 0;             /* nobody scrolls that long */
	/* The page was scrolled, or a menu was open: go back to the part that still moves */
	if (vid.active && !vid.shrunk) {
		struct rect p0 = tile_rect(m.x0, m.y0), p1 = slow ? tile_rect(m.x1 - 1, m.y1 - 1) : p0;
		struct rect p = rect_union(&p0, &p1);
		if (!slow || rect_area(&p) * 10 > rect_area(&vid.r) * 7)
			vid.wide = vid.now;
		else if (vid.now - vid.wide > SHRINK_MS && slow * 25 >= TW * TH) {
			vid.shrunk = 1;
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
		vid.start = vid.wide = vid.now;
		vid.scroll = scroll;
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

/* --- Fast mode: kindle-kdc draws fast.r, nobody else touches the panel there --- */

#define FAST_RETRY_MS 60000         /* after kdc refused (battery low...) */
#define FAST_CLEAN_IDLE_MS 10000    /* whole screen: clean when still for this long... */
#define FAST_CLEAN_SCREENS 150      /* ...and this many screens' worth of tiles changed */


static uint8_t fast_grey(const uint8_t *s)
{
	int l = (77 * s[0] + 150 * s[1] + 29 * s[2]) >> 8;
	return l >= fast.white ? 255 : l <= NEAR_BLACK ? 0 : (uint8_t)l;
}

static void fast_line(const uint8_t *restrict s, uint8_t *restrict d, int n)
{
	const uint8x8_t r = vdup_n_u8(77), g = vdup_n_u8(150), b = vdup_n_u8(29);
	const uint8x16_t white = vdupq_n_u8((uint8_t)fast.white), black = vdupq_n_u8(NEAR_BLACK);
	int i = 0;
	for (; i + 16 <= n; i += 16) {
		uint8x16x4_t p = vld4q_u8(s + i * 4);
		__builtin_prefetch(s + i * 4 + 384);
		uint16x8_t lo = vmull_u8(vget_low_u8(p.val[0]), r), hi = vmull_u8(vget_high_u8(p.val[0]), r);
		lo = vmlal_u8(lo, vget_low_u8(p.val[1]), g);
		hi = vmlal_u8(hi, vget_high_u8(p.val[1]), g);
		lo = vmlal_u8(lo, vget_low_u8(p.val[2]), b);
		hi = vmlal_u8(hi, vget_high_u8(p.val[2]), b);
		uint8x16_t l = vcombine_u8(vshrn_n_u16(lo, 8), vshrn_n_u16(hi, 8));
		l = vorrq_u8(l, vcgeq_u8(l, white));
		vst1q_u8(d + i, vbicq_u8(l, vcleq_u8(l, black)));
	}
	for (; i < n; i++)
		d[i] = fast_grey(s + i * 4);
}

/* Leaves the panel as it is; the caller redraws the area. */
static void fast_stop(const char *why)
{
	kdc_stats_t st;
	if (!fast.k)
		return;
	kdc_get_stats(fast.k, &st);
	fprintf(stderr, "pw5-eink-bridge: fast off (%s), %llu frames, %llu replaced, %llu updates, %.0f ms each, reading %.1f ms, %d C\n",
	        why, (unsigned long long)st.frames_in, (unsigned long long)st.frames_dropped,
	        (unsigned long long)st.updates, st.avg_scan_ms,
	        fast.frames ? fast.spent / 1e3 / fast.frames : 0, st.temperature_c);
	kdc_close(fast.k);
	fast.k = NULL;
	/* The panel no longer shows what "shown" says: no grey has this value */
	for (int y = fast.r.y0; y < fast.r.y1; y++)
		memset(g_shown + (size_t)y * g_dstride + fast.r.x0, 1, (size_t)(fast.r.x1 - fast.r.x0));
}

/* Hands r to kdc, starting with the current frame. interactive: react at once instead of
 * collecting frames, which is steadier for video. Returns 0 if kdc refuses. */
static int fast_start(const uint8_t *src, struct rect r, int interactive)
{
	if (!fast.enabled || vid.now < fast.retry)
		return 0;
	uint8_t *first = fast.grey ? fast.grey : (fast.grey = malloc((size_t)W * (size_t)H));
	if (!first)
		return 0;
	memset(first, 255, (size_t)W * (size_t)H);
	flight_drain();
	fast.white = interactive ? 232 : NEAR_WHITE;
	for (int y = r.y0; y < r.y1; y++)
		fast_line(src + (size_t)y * g_sstride + (size_t)r.x0 * 4,
		          first + (size_t)y * (size_t)W + r.x0, r.x1 - r.x0);
	kdc_config_t c;
	kdc_config_default(&c);
	c.mode = KDC_MODE_STREAM;
	c.stream_hold_ms = interactive ? 0 : -1;
	c.stream_repaint_ms = 0;        /* it darkens black, but is seen as a flicker */
	c.stream_tone = 1.25;
	c.stream_area = (kdc_rect_t){ r.x0, r.y0, r.x1 - r.x0, r.y1 - r.y0 };
	c.stream_first = first;
	c.clean_on_close = 0;           /* the caller draws greys there next */
	int rc = kdc_open(&fast.k, &c);
	fast.r = r;
	if (rc != KDC_OK) {
		fprintf(stderr, "pw5-eink-bridge: no fast mode: %s\n", fast.k ? kdc_last_error(fast.k) : "kdc");
		kdc_close(fast.k);
		fast.k = NULL;
		fast.retry = now_ms() + FAST_RETRY_MS;
		return 0;
	}
	fprintf(stderr, "pw5-eink-bridge: fast on, %dx%d+%d+%d%s\n", r.x1 - r.x0, r.y1 - r.y0, r.x0, r.y0,
	        interactive ? ", whole screen" : "");
	fast.last = fast.cleaned = now_ms();
	fast.worn = fast.spent = 0;
	fast.frames = 0;
	fast.again = 1;
	return 1;
}

/* Gives kdc what changed. 1 = something did, 0 = nothing, -1 = kdc stopped. Android's frame is read
 * only once and only in greys: that copy is what limits the frame rate. */
static int fast_draw(const uint8_t *src)
{
	const struct rect *r = &fast.r;
	const size_t w = (size_t)(r->x1 - r->x0);
	kdc_rect_t dmg[MAX_TY];
	uint8_t *out = kdc_frame_begin(fast.k, 0);
	struct timespec a, b;
	int n = 0;
	clock_gettime(CLOCK_MONOTONIC, &a);
	for (int ty = r->y0 / TILE; ty * TILE < r->y1; ty++) {
		uint8_t hit[MAX_TX] = { 0 };
		int y1 = (ty + 1) * TILE < r->y1 ? (ty + 1) * TILE : r->y1, left = MAX_TX, right = -1, tries = 0;
	again:
		for (int y = ty * TILE; y < y1; y++) {
			size_t at = (size_t)y * (size_t)W;
			fast_line(src + (size_t)y * g_sstride + (size_t)r->x0 * 4, out + at + r->x0, (int)w);
			if (memcmp(out + at + r->x0, fast.grey + at + r->x0, w) == 0)
				continue;
			for (int x = r->x0; x < r->x1; x += TILE)
				if (!hit[x / TILE])
					hit[x / TILE] = memcmp(out + at + x, fast.grey + at + x,
					                       (size_t)(r->x1 - x < TILE ? r->x1 - x : TILE)) != 0;
			memcpy(fast.grey + at + r->x0, out + at + r->x0, w);
		}
		if (page_gone(&src) && ++tries < 4)
			goto again;
		for (int tx = 0; tx < TW; tx++)
			if (hit[tx]) {
				tile_moved(tx, ty);
				fast.worn++;
				left = tx < left ? tx : left;
				right = tx;
			}
		if (right < 0)
			continue;
		int x1 = (right + 1) * TILE < r->x1 ? (right + 1) * TILE : r->x1;
		dmg[n++] = (kdc_rect_t){ left * TILE, ty * TILE, x1 - left * TILE, y1 - ty * TILE };
	}
	clock_gettime(CLOCK_MONOTONIC, &b);
	fast.spent += (b.tv_sec - a.tv_sec) * 1000000LL + (b.tv_nsec - a.tv_nsec) / 1000;
	fast.frames++;
	if (n == 0)
		return 0;
	fast.last = vid.now;
	return kdc_frame_publish(fast.k, dmg, n) == KDC_OK ? 1 : -1;
}

/* One look at Android's frame. Without a page flip one more look follows, for a frame that was
 * still being drawn at the last one, then only a rare one. */
static int fast_tick(const uint8_t *src, int flipped, int whole)
{
	static int ticks;
	int rc = 0;
	if (flipped || fast.again || ++ticks >= 40) {
		ticks = 0;
		rc = fast_draw(src);
		fast.again = flipped;
	}
	if (rc < 0)
		return rc;
	int64_t idle = vid.now - fast.last;
	if (whole && idle > FAST_CLEAN_IDLE_MS && fast.worn > (int64_t)FAST_CLEAN_SCREENS * TW * TH) {
		kdc_clean(fast.k);
		fast.cleaned = vid.now;
		fast.worn = 0;
	}
	return rc;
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
		"  --kdc              Draw video with kindle-kdc: smoother, Paperwhite 5 only\n"
		"  --fast-app-file <path> While it exists a video app is in front: react to motion sooner, never blink\n"
		"  --refresh-file <path> When this file appears, remove it and redraw the whole screen\n"
		"  --fast-file <path> While this file exists, draw the whole screen that way (with --kdc)\n"
		"  --flash-pages <N>  One cleaning flash every N page changes (default 40, 0 = never)\n"
		"  --log              Print every refresh: U time #id x y w h waveform mode reason, D = done\n",
		prog);
}

int main(int argc, char **argv)
{
	const char *fb_path = "/dev/fb0", *src_path = NULL, *fast_file = NULL, *fast_app_file = NULL, *refresh_file = NULL;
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
		else if (!strcmp(argv[i], "--kdc")) fast.enabled = 1;
		else if (!strcmp(argv[i], "--fast-file") && i + 1 < argc) fast_file = argv[++i];
		else if (!strcmp(argv[i], "--fast-app-file") && i + 1 < argc) fast_app_file = argv[++i];
		else if (!strcmp(argv[i], "--refresh-file") && i + 1 < argc) refresh_file = argv[++i];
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
	g_sfd = sfd;
	g_smem = smem;
	g_smem_len = sfix.smem_len;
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
	const int64_t t_begin = now_ms();
	int first = 1, torn = 0, ticks = 0, phase = 0;
	uint32_t seen = 0;
	int64_t t_first = 0, t_last = 0;    /* oldest change not drawn yet, newest change */
	int whole = 0;                      /* fast mode for the whole screen is on */
	int64_t t_file = 0, t_refresh = 0;

	while (g_running) {
		size_t off = 0;
		if (ioctl(sfd, FBIOGET_VSCREENINFO, &svar) == 0)
			off = (size_t)svar.yoffset * g_sstride;
		if (off + sframe > sfix.smem_len)
			off = 0;
		const uint8_t *src = smem + off;
		g_page = svar.yoffset;
		int flipped = svar.yoffset != seen;
		vid.now = now_ms();

		if (refresh_file && vid.now - t_refresh > 200) {
			t_refresh = vid.now;
			if (unlink(refresh_file) == 0) {
				if (whole) {
					kdc_clean(fast.k);
				} else {
					fast_stop("refresh");
					vid.active = 0;
					first = 1;
				}
			}
		}

		if (fast.enabled && fast_file && !first && vid.now - t_file > 300) {
			t_file = vid.now;
			int on = access(fast_file, F_OK) == 0;
			int app = fast_app_file && access(fast_app_file, F_OK) == 0;
			if (app != vid.app)
				fprintf(stderr, "pw5-eink-bridge: video app %s\n", app ? "in front" : "gone");
			vid.app = app;
			if (on && !whole && vid.now >= fast.retry) {
				fast_stop("whole screen");
				vid.active = 0;
				whole = fast_start(src, screen, 1);
				if (!whole && memchr(g_shown, 1, frame))
					first = 1;
				memset(dirty, 0, sizeof(dirty));
				seen = svar.yoffset;
			} else if (!on && whole) {
				fast_stop("switched off");
				whole = 0;
				first = 1;
			} else if (!on) {
				fast.retry = 0;
			}
		}
		if (whole) {
			seen = svar.yoffset;
			if (fast_tick(src, flipped, 1) < 0) {
				fast_stop(kdc_last_error(fast.k));
				fast.retry = vid.now + FAST_RETRY_MS;
				whole = 0;
				first = 1;
			}
			memset(vid.last, 0, sizeof(vid.last));
			usleep(vid.now - fast.last > 2000 ? 15000 : 5000);
			continue;
		}

		int vc = vid.enabled && !first ? video_track() : 0;
		if (vc < 0) {
			/* Motion stopped: greys again. This does not blink; clean_worn() removes the traces
			 * once the whole screen has been still for a while. */
			struct rect v = vid.r;
			int c, s;
			fast_stop("video over");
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
			mark_drawn(&v, 0);
			for (int y = v.y0; y < v.y1; y += TILE)
				for (int x = v.x0; x < v.x1; x += TILE)
					draws[y / TILE][x / TILE] = CLEAN_DRAWS;
			t_last = now_ms();
			send_update(v, WAVEFORM_MODE_GL16, UPDATE_MODE_PARTIAL, "video-end", c);
		} else if (vc > 0) {
			fprintf(stderr, "pw5-eink-bridge: video on, %dx%d+%d+%d\n", vid.r.x1 - vid.r.x0,
			        vid.r.y1 - vid.r.y0, vid.r.x0, vid.r.y0);
			fast_stop("larger area");
			fast_start(src, vid.r, 0);
		}
		if (vid.active && fast.k) {
			int rc = fast_tick(src, flipped, 0);
			vid.frames += rc > 0;
			if (rc < 0) {
				fast_stop(kdc_last_error(fast.k));
				fast.retry = vid.now + FAST_RETRY_MS;
				vc = 1;         /* go on with plain A2, starting from any grey */
			}
		}
		if (vid.active && !fast.k && (vc > 0 || flipped)) {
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
			torn = g_page != seen || (ioctl(sfd, FBIOGET_VSCREENINFO, &svar) == 0 && svar.yoffset != seen);
			if (changed) {
				t_last = now_ms();
				if (t_first == 0)
					t_first = t_last;
			}
		}
		/* Android's screen is empty until the boot logo is there. Leave the panel alone so long. */
		if (first && vid.now - t_begin < BLANK_MS && memcmp(g_want, g_want + 1, (size_t)W - 1) == 0) {
			int y = 1;
			while (y < H && memcmp(g_want, g_want + (size_t)y * g_dstride, (size_t)W) == 0)
				y++;
			if (y == H) {
				usleep(150000);
				continue;
			}
		}
		if (first) {
			memcpy(g_fbmem, g_want, frame);
			memcpy(g_shown, g_want, frame);
			memset(dirty, 0, sizeof(dirty));
			memset(vid.last, 0, sizeof(vid.last));      /* reading it all again is not motion */
			send_update(screen, WAVEFORM_MODE_GC16, UPDATE_MODE_FULL, "start", W * H);
			first = 0;
			t_first = 0;
		}

		int64_t now = now_ms();
		if (memchr(dirty, 1, sizeof(dirty)) == NULL) {
			t_first = 0;
			if (t_last && now - t_last > CLEAN_IDLE_MS && !vid.active) {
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
	fast_stop("exit");
	flight_drain();
	return 0;
}
