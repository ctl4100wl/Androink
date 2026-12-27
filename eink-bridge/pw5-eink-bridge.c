/*
 * pw5-eink-bridge: Live E-Ink display bridge for Kindle Paperwhite 5
 * (bellatrix / MT8110 / hwtcon_v2 framebuffer on 4.9.77-lab126).
 *
 * Modes:
 *   --print-res
 *     Opens --fb (default /dev/fb0), prints "<xres> <yres>" and exits.
 *
 *   --mode convert --src /dev/fb1 [--bpp 32|16] [--dither]
 *     Reads Android SurfaceFlinger's 32bpp RGBA8888 / 16bpp RGB565 backing
 *     framebuffer (/dev/fb1 created by vfb_pw5.ko, or a raw file/shm buffer),
 *     automatically tracks fbdev double-buffer yoffset page flips via
 *     FBIOGET_VSCREENINFO, converts dirty pixels to PW5 8bpp Y8 grayscale
 *     (optional 4x4 Bayer ordered dithering), writes to /dev/fb0, and sends
 *     MXCFB_SEND_UPDATE for the changed bounding rectangle.
 *
 *   --mode refresh
 *     Monitors /dev/fb0 directly for changes and sends MXCFB_SEND_UPDATE ioctls.
 *
 * Uses the exact Lab126 hwtcon_v2 ioctl ABI from kernel/include/linux/hwtcon_ioctl_cmd.h.
 */

#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <linux/fb.h>
#include <linux/ioctl.h>
#include <linux/types.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/stat.h>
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

static volatile sig_atomic_t g_running = 1;
static __u32 g_marker = 1;

static void handle_sig(int sig)
{
	(void)sig;
	g_running = 0;
}

static const uint8_t bayer4x4[4][4] = {
	{  0,  8,  2, 10 },
	{ 12,  4, 14,  6 },
	{  3, 11,  1,  9 },
	{ 15,  7, 13,  5 },
};

static inline uint8_t rgb_to_y8(uint8_t r, uint8_t g, uint8_t b, int x, int y, int dither)
{
	int luma = (77 * r + 150 * g + 29 * b) >> 8;
	if (dither) {
		/* 16 grey levels (0..15 -> 0x00..0xFF); pure black and white stay undithered */
		int level = (luma + bayer4x4[y & 3][x & 3]) / 17;
		luma = (level > 15 ? 15 : level) * 17;
	}
	return (uint8_t)luma;
}

static int send_update(int fb_fd, uint32_t left, uint32_t top, uint32_t width, uint32_t height,
                       uint32_t waveform, uint32_t update_mode, int wait_complete)
{
	struct mxcfb_update_data upd;
	memset(&upd, 0, sizeof(upd));
	upd.update_region.left   = left;
	upd.update_region.top    = top;
	upd.update_region.width  = width;
	upd.update_region.height = height;
	upd.waveform_mode        = waveform;
	upd.update_mode          = update_mode;
	upd.update_marker        = g_marker++;
	if (g_marker == 0) g_marker = 1;
	upd.temp                 = TEMP_USE_AMBIENT;
	upd.hist_bw_waveform_mode   = WAVEFORM_MODE_DU;
	upd.hist_gray_waveform_mode = WAVEFORM_MODE_GL16;

	if (ioctl(fb_fd, MXCFB_SEND_UPDATE, &upd) < 0) {
		fprintf(stderr, "pw5-eink-bridge: MXCFB_SEND_UPDATE failed (%ux%u+%u+%u wf=%u): %s\n",
		        width, height, left, top, waveform, strerror(errno));
		return -1;
	}

	if (wait_complete) {
		struct mxcfb_update_marker_data mk;
		mk.update_marker = upd.update_marker;
		mk.collision_test = 0;
		(void)ioctl(fb_fd, MXCFB_WAIT_FOR_UPDATE_COMPLETE, &mk);
	}
	return 0;
}

static void usage(const char *prog)
{
	fprintf(stderr,
		"Usage: %s [options]\n"
		"  --fb <path>         Target E-Ink framebuffer (default: /dev/fb0)\n"
		"  --print-res         Print '<xres> <yres>' of --fb and exit\n"
		"  --mode <mode>       refresh | convert (default: refresh)\n"
		"  --src <path>        Source fbdev (/dev/fb1) or raw buffer for convert mode\n"
		"  --src-width <px>    Source width for raw file mode (auto for fbdev)\n"
		"  --src-height <px>   Source height for raw file mode (auto for fbdev)\n"
		"  --bpp <16|32>       Source bpp for raw file mode (auto for fbdev)\n"
		"  --interval <ms>     Poll interval in ms (default: 100)\n"
		"  --waveform <name>   du | gl16 | gc16 | a2 | auto (default: gl16)\n"
		"  --full-every <N>    Full GC16 refresh every N partial updates (default: 20, 0=off)\n"
		"  --dither            Enable 4x4 Bayer ordered dithering in convert mode\n"
		"  --video             Fast black/white (A2) updates for areas in constant motion\n"
		"  --src-hz <N>        Refresh rate the source fbdev reports; Android draws at most this fast.\n"
		"                      Set before SurfaceFlinger starts\n"
		"  --once              Run a single full pass and exit\n"
		"  --wait              Wait for update completion on each ioctl\n",
		prog);
}

static uint32_t parse_waveform(const char *name)
{
	if (!strcmp(name, "du"))   return WAVEFORM_MODE_DU;
	if (!strcmp(name, "gl16")) return WAVEFORM_MODE_GL16;
	if (!strcmp(name, "gc16")) return WAVEFORM_MODE_GC16;
	if (!strcmp(name, "a2"))   return WAVEFORM_MODE_A2;
	if (!strcmp(name, "auto")) return WAVEFORM_MODE_AUTO;
	return WAVEFORM_MODE_GL16;
}

/* Compare source rows with the last converted copy: all of them, or only every
 * IDLE_STEP-th row starting at phase. Returns 1 when any differs. */
#define IDLE_STEP 16
static int rows_differ(const uint8_t *src, const uint8_t *copy, int h, uint32_t stride,
                       size_t row_bytes, int phase)
{
	for (int y = phase; y < h; y += IDLE_STEP)
		if (memcmp(src + (size_t)y * stride, copy + (size_t)y * stride, row_bytes) != 0)
			return 1;
	return 0;
}

/*
 * Video mode. The screen is watched in 32x32 tiles. When a large area keeps changing for over
 * a second it is treated as video: that rectangle is drawn in pure black and white (8x8 ordered
 * dither) with the panel's fast A2 waveform, paced by the panel itself. Everything else keeps
 * the normal grey path. When the motion stops the rectangle gets one clean grey refresh.
 */
#define TILE 32
#define MAX_TX 64
#define MAX_TY 80
#define GAP_MS 700          /* a longer pause than this restarts a tile's "in motion" clock */
#define ENTER_MS 1200
#define EXIT_MS 1200

struct rect { int x0, y0, x1, y1; };   /* x1, y1 exclusive */

static struct {
	int enabled, active, entered_tiles;
	struct rect r;
	int64_t now, quiet_since;
	int64_t since[MAX_TY][MAX_TX], last[MAX_TY][MAX_TX];
	uint8_t thr[8][MAX_TX * TILE];
	uint8_t line[MAX_TX * TILE];
} vid;

static int64_t now_ms(void)
{
	struct timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (int64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

static void video_init(int w, int h)
{
	static const uint8_t b8[8][8] = {
		{  0, 32,  8, 40,  2, 34, 10, 42 }, { 48, 16, 56, 24, 50, 18, 58, 26 },
		{ 12, 44,  4, 36, 14, 46,  6, 38 }, { 60, 28, 52, 20, 62, 30, 54, 22 },
		{  3, 35, 11, 43,  1, 33,  9, 41 }, { 51, 19, 59, 27, 49, 17, 57, 25 },
		{ 15, 47,  7, 39, 13, 45,  5, 37 }, { 63, 31, 55, 23, 61, 29, 53, 21 },
	};
	if (w > MAX_TX * TILE || h > MAX_TY * TILE) {
		vid.enabled = 0;
		return;
	}
	for (int y = 0; y < 8; y++)
		for (int x = 0; x < MAX_TX * TILE; x++)
			vid.thr[y][x] = (uint8_t)(b8[y][x & 7] * 4 + 2);
}

static inline void tile_changed(int x, int y)
{
	int tx = x / TILE, ty = y / TILE;
	if (vid.last[ty][tx] == vid.now)
		return;
	if (vid.now - vid.last[ty][tx] > GAP_MS)
		vid.since[ty][tx] = vid.now;
	vid.last[ty][tx] = vid.now;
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
static int video_convert(const uint8_t *src, uint32_t src_stride, uint8_t *fb_mem, uint8_t *prev,
                         uint32_t dst_stride, struct rect *d)
{
	const struct rect *v = &vid.r;
	int dirty = 0;
	*d = (struct rect){ v->x1, v->y1, v->x0, v->y0 };
	for (int y = v->y0; y < v->y1; y++) {
		uint8_t *dst = fb_mem + (size_t)y * dst_stride, *prv = prev + (size_t)y * dst_stride;
		video_line(src + (size_t)y * src_stride + (size_t)v->x0 * 4, vid.thr[y & 7] + v->x0,
		           vid.line, v->x1 - v->x0);
		for (int x = v->x0; x < v->x1; x += TILE) {
			int n = v->x1 - x < TILE ? v->x1 - x : TILE;
			const uint8_t *l = vid.line + (x - v->x0);
			if (memcmp(l, prv + x, (size_t)n) == 0)
				continue;
			memcpy(dst + x, l, (size_t)n);
			memcpy(prv + x, l, (size_t)n);
			tile_changed(x, y);
			if (x < d->x0) d->x0 = x;
			if (x + n > d->x1) d->x1 = x + n;
			if (y < d->y0) d->y0 = y;
			d->y1 = y + 1;
			dirty = 1;
		}
	}
	return dirty;
}

/* Look at the tiles: 1 = video started or its rectangle grew, -1 = it stopped, 0 = no change */
static int video_track(int w, int h)
{
	int tw = (w + TILE - 1) / TILE, th = (h + TILE - 1) / TILE;
	int hot = 0, moving = 0;
	struct rect b = { tw, th, 0, 0 };
	for (int y = 0; y < th; y++)
		for (int x = 0; x < tw; x++) {
			if (vid.last[y][x] == 0 || vid.now - vid.last[y][x] > GAP_MS)
				continue;
			moving++;
			if (vid.last[y][x] - vid.since[y][x] < ENTER_MS)
				continue;
			hot++;
			if (x < b.x0) b.x0 = x;
			if (x + 1 > b.x1) b.x1 = x + 1;
			if (y < b.y0) b.y0 = y;
			if (y + 1 > b.y1) b.y1 = y + 1;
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
	int area = (b.x1 - b.x0) * (b.y1 - b.y0);
	if (hot * 25 < tw * th || hot * 10 < area * 3)
		return 0;
	if ((b.x1 - b.x0) * 10 > tw * 7) { b.x0 = 0; b.x1 = tw; }
	struct rect p = { b.x0 * TILE, b.y0 * TILE, b.x1 * TILE < w ? b.x1 * TILE : w, b.y1 * TILE < h ? b.y1 * TILE : h };
	if (vid.active) {
		if (vid.r.x0 < p.x0) p.x0 = vid.r.x0;
		if (vid.r.y0 < p.y0) p.y0 = vid.r.y0;
		if (vid.r.x1 > p.x1) p.x1 = vid.r.x1;
		if (vid.r.y1 > p.y1) p.y1 = vid.r.y1;
		if (memcmp(&p, &vid.r, sizeof(p)) == 0)
			return 0;
	}
	vid.r = p;
	vid.active = 1;
	vid.entered_tiles = hot;
	vid.quiet_since = vid.now;
	return 1;
}

/* src_copy (optional) holds the source rows already converted; equal rows are skipped. */
static void convert_frame(const uint8_t *src_base, int src_w, int src_h, uint32_t src_stride,
                          int src_bpp, uint8_t *fb_mem, uint8_t *prev, uint32_t dst_w, uint32_t dst_h,
                          uint32_t dst_stride, int dither, int update_prev, uint8_t *src_copy,
                          uint32_t *min_x, uint32_t *min_y, uint32_t *max_x, uint32_t *max_y, int *dirty)
{
	int cw = (src_w < (int)dst_w) ? src_w : (int)dst_w;
	int ch = (src_h < (int)dst_h) ? src_h : (int)dst_h;
	for (int y = 0; y < ch; y++) {
		int vrow = vid.active && y >= vid.r.y0 && y < vid.r.y1;
		if (vrow && vid.r.x0 == 0 && vid.r.x1 >= cw)
			continue;
		const uint8_t *src_row = src_base + (size_t)y * src_stride;
		uint8_t *dst_row = fb_mem + (size_t)y * dst_stride;
		uint8_t *prv_row = prev   + (size_t)y * dst_stride;
		if (src_copy) {
			uint8_t *copy_row = src_copy + (size_t)y * src_stride;
			size_t n = (size_t)cw * (size_t)(src_bpp / 8);
			if (update_prev && memcmp(src_row, copy_row, n) == 0)
				continue;
			/* Convert from the copy, so a row changing right now is caught next time */
			memcpy(copy_row, src_row, n);
			src_row = copy_row;
		}
		for (int x = 0; x < cw; x++) {
			uint8_t r, g, b;
			if (vrow && x == vid.r.x0) {      /* video_convert() draws this part */
				x = vid.r.x1 - 1;
				continue;
			}
			if (src_bpp == 32) {
				const uint8_t *p = src_row + (size_t)x * 4;
				r = p[0]; g = p[1]; b = p[2];
			} else {
				uint16_t px = ((const uint16_t *)src_row)[x];
				r = (uint8_t)(((px >> 11) & 0x1F) * 255 / 31);
				g = (uint8_t)(((px >> 5)  & 0x3F) * 255 / 63);
				b = (uint8_t)(( px        & 0x1F) * 255 / 31);
			}
			uint8_t lum = rgb_to_y8(r, g, b, x, y, dither);
			if (!update_prev || lum != prv_row[x]) {
				dst_row[x] = lum;
				prv_row[x] = lum;
				if (vid.enabled)
					tile_changed(x, y);
				if ((uint32_t)x < *min_x) *min_x = (uint32_t)x;
				if ((uint32_t)x > *max_x) *max_x = (uint32_t)x;
				if ((uint32_t)y < *min_y) *min_y = (uint32_t)y;
				if ((uint32_t)y > *max_y) *max_y = (uint32_t)y;
				*dirty = 1;
			}
		}
	}
}

int main(int argc, char **argv)
{
	const char *fb_path = "/dev/fb0";
	const char *mode = "refresh";
	const char *src_path = NULL;
	int src_w = 0, src_h = 0, src_bpp = 32;
	uint32_t src_stride = 0;
	int interval_ms = 100;
	int src_hz = 0;
	int full_every = 20;
	int dither = 0, once = 0, wait_complete = 0, print_res = 0;
	uint32_t partial_wf = WAVEFORM_MODE_GL16;

	for (int i = 1; i < argc; i++) {
		if (!strcmp(argv[i], "--fb") && i + 1 < argc) fb_path = argv[++i];
		else if (!strcmp(argv[i], "--print-res")) print_res = 1;
		else if (!strcmp(argv[i], "--mode") && i + 1 < argc) mode = argv[++i];
		else if (!strcmp(argv[i], "--src") && i + 1 < argc) src_path = argv[++i];
		else if (!strcmp(argv[i], "--src-width") && i + 1 < argc) src_w = atoi(argv[++i]);
		else if (!strcmp(argv[i], "--src-height") && i + 1 < argc) src_h = atoi(argv[++i]);
		else if (!strcmp(argv[i], "--bpp") && i + 1 < argc) src_bpp = atoi(argv[++i]);
		else if (!strcmp(argv[i], "--interval") && i + 1 < argc) interval_ms = atoi(argv[++i]);
		else if (!strcmp(argv[i], "--waveform") && i + 1 < argc) partial_wf = parse_waveform(argv[++i]);
		else if (!strcmp(argv[i], "--full-every") && i + 1 < argc) full_every = atoi(argv[++i]);
		else if (!strcmp(argv[i], "--dither")) dither = 1;
		else if (!strcmp(argv[i], "--video")) vid.enabled = 1;
		else if (!strcmp(argv[i], "--src-hz") && i + 1 < argc) src_hz = atoi(argv[++i]);
		else if (!strcmp(argv[i], "--once")) once = 1;
		else if (!strcmp(argv[i], "--wait")) wait_complete = 1;
		else if (!strcmp(argv[i], "-h") || !strcmp(argv[i], "--help")) { usage(argv[0]); return 0; }
		else { fprintf(stderr, "Unknown option: %s\n", argv[i]); usage(argv[0]); return 1; }
	}

	int fb_fd = open(fb_path, print_res ? O_RDONLY : O_RDWR);
	if (fb_fd < 0) {
		fprintf(stderr, "pw5-eink-bridge: open(%s): %s\n", fb_path, strerror(errno));
		return 1;
	}

	struct fb_fix_screeninfo finfo;
	struct fb_var_screeninfo vinfo;
	if (ioctl(fb_fd, FBIOGET_FSCREENINFO, &finfo) < 0 ||
	    ioctl(fb_fd, FBIOGET_VSCREENINFO, &vinfo) < 0) {
		fprintf(stderr, "pw5-eink-bridge: FBIOGET_*SCREENINFO(%s): %s\n", fb_path, strerror(errno));
		close(fb_fd);
		return 1;
	}

	if (print_res) {
		printf("%u %u\n", vinfo.xres, vinfo.yres);
		close(fb_fd);
		return 0;
	}

	int is_convert = !strcmp(mode, "convert");
	if (is_convert && !src_path) {
		fprintf(stderr, "pw5-eink-bridge: --src is required in convert mode\n");
		close(fb_fd);
		return 1;
	}
	if (interval_ms < 16) interval_ms = 16;

	signal(SIGINT, handle_sig);
	signal(SIGTERM, handle_sig);

	uint32_t w = vinfo.xres;
	uint32_t h = vinfo.yres;
	uint32_t stride = finfo.line_length;
	uint32_t bpp = vinfo.bits_per_pixel;
	size_t fb_map_size = finfo.smem_len;
	size_t frame_bytes = (size_t)stride * h;

	fprintf(stderr, "pw5-eink-bridge: target='%s' id='%s' %ux%u stride=%u bpp=%u mode=%s\n",
	        fb_path, finfo.id, w, h, stride, bpp, mode);

	uint8_t *fb_mem = mmap(NULL, fb_map_size, PROT_READ | PROT_WRITE, MAP_SHARED, fb_fd, 0);
	if (fb_mem == MAP_FAILED) {
		fprintf(stderr, "pw5-eink-bridge: mmap(%s): %s\n", fb_path, strerror(errno));
		close(fb_fd);
		return 1;
	}

	uint8_t *prev = calloc(1, frame_bytes);
	if (!prev) {
		fprintf(stderr, "pw5-eink-bridge: OOM allocating shadow buffer\n");
		munmap(fb_mem, fb_map_size);
		close(fb_fd);
		return 1;
	}
	if (!is_convert) {
		memcpy(prev, fb_mem, frame_bytes);
	}

	int src_fd = -1;
	int src_is_fbdev = 0;
	uint8_t *src_mem = NULL;
	size_t src_size = 0;
	struct fb_fix_screeninfo src_finfo;
	struct fb_var_screeninfo src_vinfo;

	if (is_convert) {
		src_fd = open(src_path, O_RDONLY);
		if (src_fd < 0) {
			fprintf(stderr, "pw5-eink-bridge: open(%s): %s\n", src_path, strerror(errno));
			free(prev);
			munmap(fb_mem, fb_map_size);
			close(fb_fd);
			return 1;
		}

		if (ioctl(src_fd, FBIOGET_FSCREENINFO, &src_finfo) == 0 &&
		    ioctl(src_fd, FBIOGET_VSCREENINFO, &src_vinfo) == 0) {
			src_is_fbdev = 1;
			if (src_hz > 0) {
				/* The panel shows about 10 frames a second; composing 60 only burns CPU */
				struct fb_var_screeninfo v = src_vinfo;
				uint64_t px = (uint64_t)(v.xres + v.left_margin + v.right_margin) *
				              (v.yres + v.upper_margin + v.lower_margin);
				v.pixclock = (uint32_t)(1000000000000ULL / (px * (uint64_t)src_hz));
				if (ioctl(src_fd, FBIOPUT_VSCREENINFO, &v) < 0 ||
				    ioctl(src_fd, FBIOGET_VSCREENINFO, &src_vinfo) < 0)
					fprintf(stderr, "pw5-eink-bridge: --src-hz: %s\n", strerror(errno));
				fprintf(stderr, "pw5-eink-bridge: src pixclock=%u\n", src_vinfo.pixclock);
			}
			src_w = (int)src_vinfo.xres;
			src_h = (int)src_vinfo.yres;
			src_bpp = (int)src_vinfo.bits_per_pixel;
			src_stride = src_finfo.line_length;
			src_size = src_finfo.smem_len;
			fprintf(stderr, "pw5-eink-bridge: src fbdev='%s' id='%s' %dx%d yres_v=%u stride=%u %dbpp smem=%zu\n",
			        src_path, src_finfo.id, src_w, src_h, src_vinfo.yres_virtual,
			        src_stride, src_bpp, src_size);
		} else {
			if (src_w <= 0) src_w = (int)w;
			if (src_h <= 0) src_h = (int)h;
			if (src_bpp != 16 && src_bpp != 32) src_bpp = 32;
			src_stride = (uint32_t)src_w * (uint32_t)(src_bpp / 8);
			src_size = (size_t)src_stride * (size_t)src_h;
			fprintf(stderr, "pw5-eink-bridge: src raw='%s' %dx%d stride=%u %dbpp dither=%d\n",
			        src_path, src_w, src_h, src_stride, src_bpp, dither);
		}

		src_mem = mmap(NULL, src_size, PROT_READ, MAP_SHARED, src_fd, 0);
		if (src_mem == MAP_FAILED) {
			fprintf(stderr, "pw5-eink-bridge: mmap(%s): %s\n", src_path, strerror(errno));
			close(src_fd);
			free(prev);
			munmap(fb_mem, fb_map_size);
			close(fb_fd);
			return 1;
		}
	}

	if (once) {
		uint32_t min_x = 0, min_y = 0, max_x = w - 1, max_y = h - 1;
		int dirty = 0;
		if (is_convert && bpp == 8) {
			const uint8_t *base = src_mem;
			if (src_is_fbdev && ioctl(src_fd, FBIOGET_VSCREENINFO, &src_vinfo) == 0) {
				size_t off = (size_t)src_vinfo.yoffset * src_stride;
				if (off + (size_t)src_h * src_stride <= src_size)
					base = src_mem + off;
			}
			convert_frame(base, src_w, src_h, src_stride, src_bpp,
			              fb_mem, prev, w, h, stride, dither, 0, NULL,
			              &min_x, &min_y, &max_x, &max_y, &dirty);
		}
		int rc = send_update(fb_fd, 0, 0, w, h, WAVEFORM_MODE_GC16, UPDATE_MODE_FULL, 1);
		if (src_mem) munmap(src_mem, src_size);
		if (src_fd >= 0) close(src_fd);
		free(prev);
		munmap(fb_mem, fb_map_size);
		close(fb_fd);
		return rc == 0 ? 0 : 1;
	}

	int partial_count = 0;
	int vframes = 0;
	int64_t vstart = 0, vwait = 0;
	if (!is_convert || bpp != 8 || src_bpp != 32 || src_w != (int)w || src_h != (int)h)
		vid.enabled = 0;
	if (vid.enabled)
		video_init((int)w, (int)h);
	/* The shadow buffer starts zeroed (= black), so the first convert pass must write
	 * every pixel or whatever the Kindle last drew stays visible under black areas. */
	int first = is_convert;
	int torn = 0;
	int phase = 0;
	uint32_t last_yoffset = 0;
	/* Without this copy (OOM) every tick converts the whole frame: slower, still correct */
	uint8_t *src_copy = is_convert ? malloc((size_t)src_h * src_stride) : NULL;
	uint32_t min_x = w, min_y = h, max_x = 0, max_y = 0;
	int dirty = 0;
	while (g_running) {
		if (!torn) {
			min_x = w; min_y = h; max_x = 0; max_y = 0;
			dirty = 0;
		}

		if (is_convert && bpp == 8) {
			const uint8_t *base = src_mem;
			if (src_is_fbdev && ioctl(src_fd, FBIOGET_VSCREENINFO, &src_vinfo) == 0) {
				size_t off = (size_t)src_vinfo.yoffset * src_stride;
				if (off + (size_t)src_h * src_stride <= src_size)
					base = src_mem + off;
			}
			vid.now = now_ms();
			int change = vid.enabled && !first ? video_track((int)w, (int)h) : 0;
			if (change < 0) {
				/* Motion stopped: redraw the rectangle in greys, with one clean refresh */
				struct rect v = vid.r;
				fprintf(stderr, "pw5-eink-bridge: video off, %d frames in %lld ms, panel busy %lld ms\n",
				        vframes, (long long)(vid.now - vstart), (long long)vwait);
				for (int y = v.y0; src_copy && y < v.y1; y++)   /* force these rows */
					src_copy[(size_t)y * src_stride] = (uint8_t)~base[(size_t)y * src_stride];
				convert_frame(base, src_w, src_h, src_stride, src_bpp, fb_mem, prev, w, h, stride,
				              dither, 1, src_copy, &min_x, &min_y, &max_x, &max_y, &dirty);
				memset(vid.last, 0, sizeof(vid.last));
				send_update(fb_fd, (uint32_t)v.x0, (uint32_t)v.y0, (uint32_t)(v.x1 - v.x0),
				            (uint32_t)(v.y1 - v.y0), WAVEFORM_MODE_GC16, UPDATE_MODE_FULL, 1);
				torn = 0;
				partial_count = 0;
			} else if (change > 0) {
				fprintf(stderr, "pw5-eink-bridge: video on, %dx%d+%d+%d\n", vid.r.x1 - vid.r.x0,
				        vid.r.y1 - vid.r.y0, vid.r.x0, vid.r.y0);
				vframes = 0;
				vwait = 0;
				vstart = vid.now;
			}
			if (vid.active && (change > 0 || src_vinfo.yoffset != last_yoffset)) {
				/* A2 only moves between black and white; DU gets there from any grey. Waiting
				 * for each update keeps the panel's queue empty and sets the frame rate. */
				struct rect d;
				if (video_convert(base, src_stride, fb_mem, prev, stride, &d)) {
					int64_t t0 = now_ms();
					send_update(fb_fd, (uint32_t)d.x0, (uint32_t)d.y0, (uint32_t)(d.x1 - d.x0),
					            (uint32_t)(d.y1 - d.y0),
					            change > 0 ? WAVEFORM_MODE_DU : WAVEFORM_MODE_A2,
					            UPDATE_MODE_PARTIAL, 1);
					vframes++;
					vwait += now_ms() - t0;
					if (now_ms() - t0 < 50)       /* the wait did not work: pace it ourselves */
						usleep(80000);
				}
			}
			if (vid.active && !change && src_vinfo.yoffset == last_yoffset) {
				usleep(15000);
				continue;
			}
			/* SurfaceFlinger flips pages for each new frame. With no flip, sample 1/16 of
			 * the rows (all rows are covered every 16 ticks) instead of reading 8 MB. */
			if (src_copy && src_is_fbdev && !first && !torn &&
			    src_vinfo.yoffset == last_yoffset) {
				phase = (phase + 5) % IDLE_STEP;
				if (!rows_differ(base, src_copy, src_h, src_stride,
				                 (size_t)src_w * (size_t)(src_bpp / 8), phase)) {
					usleep((useconds_t)interval_ms * 1000);
					continue;
				}
			}
			last_yoffset = src_vinfo.yoffset;
			convert_frame(base, src_w, src_h, src_stride, src_bpp,
			              fb_mem, prev, w, h, stride, dither, !first, src_copy,
			              &min_x, &min_y, &max_x, &max_y, &dirty);
			/* SurfaceFlinger flipped while we copied, so it may already be drawing into the
			 * page we read. Copy the new page before refreshing (bounded for animations). */
			uint32_t old_yoffset = src_vinfo.yoffset;
			if (src_is_fbdev && torn < 3 && !vid.active &&
			    ioctl(src_fd, FBIOGET_VSCREENINFO, &src_vinfo) == 0 &&
			    src_vinfo.yoffset != old_yoffset) {
				torn++;
				continue;
			}
			torn = 0;
		} else {
			uint32_t bytes_per_px = bpp / 8;
			if (bytes_per_px == 0) bytes_per_px = 1;
			for (uint32_t y = 0; y < h; y++) {
				const uint8_t *cur_row = fb_mem + (size_t)y * stride;
				uint8_t *prv_row       = prev   + (size_t)y * stride;
				if (memcmp(cur_row, prv_row, (size_t)w * bytes_per_px) != 0) {
					for (uint32_t x = 0; x < w; x++) {
						size_t off = (size_t)x * bytes_per_px;
						if (memcmp(cur_row + off, prv_row + off, bytes_per_px) != 0) {
							if (x < min_x) min_x = x;
							if (x > max_x) max_x = x;
						}
					}
					if (y < min_y) min_y = y;
					if (y > max_y) max_y = y;
					memcpy(prv_row, cur_row, (size_t)w * bytes_per_px);
					dirty = 1;
				}
			}
		}

		if (dirty && max_x >= min_x && max_y >= min_y) {
			uint32_t rw = (max_x - min_x) + 1;
			uint32_t rh = (max_y - min_y) + 1;
			partial_count++;

			/* No full-screen flash while a video plays */
			if (first || (full_every > 0 && partial_count >= full_every && !vid.active)) {
				send_update(fb_fd, 0, 0, w, h, WAVEFORM_MODE_GC16, UPDATE_MODE_FULL, wait_complete);
				partial_count = 0;
				first = 0;
			} else {
				send_update(fb_fd, min_x, min_y, rw, rh, partial_wf, UPDATE_MODE_PARTIAL, wait_complete);
			}
		}

		usleep((useconds_t)(vid.active ? 5 : interval_ms) * 1000);
	}

	fprintf(stderr, "pw5-eink-bridge: shutting down\n");
	if (src_mem) munmap(src_mem, src_size);
	if (src_fd >= 0) close(src_fd);
	free(prev);
	munmap(fb_mem, fb_map_size);
	close(fb_fd);
	return 0;
}
