/*
 * view.c: window for the Android 10 test machine. QEMU's own window redraws everything all the time and holds
 * up the emulated processors while it does. This one reads the picture from the machine's memory (a shared
 * file), redraws only when it changed, and sends mouse and keys over QEMU's control socket.
 *   view MEMORY_FILE OFFSET QMP_SOCKET        closing the window stops the machine
 */
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/Xatom.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>
enum { W = 1236, H = 1648 };
static int q = -1;
static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec + t.tv_nsec / 1e9; }
static void cmd(const char *s) { if (write(q, s, strlen(s)) < 0) exit(0); }
static void pos(char *b, int x, int y, int w, int h)
{
	x = x < 0 ? 0 : x >= w ? w - 1 : x; y = y < 0 ? 0 : y >= h ? h - 1 : y;
	sprintf(b, "{\"type\":\"abs\",\"data\":{\"axis\":\"x\",\"value\":%d}},{\"type\":\"abs\",\"data\":{\"axis\":\"y\",\"value\":%d}}",
		(int)((x + .5) * 32767 / w), (int)((y + .5) * 32767 / h));
}
static void mouse(int x, int y, int w, int h, int btn)	/* btn: -1 move, 0 up, 1 down */
{
	char p[300], b[600]; pos(p, x, y, w, h);
	if (btn < 0) sprintf(b, "{\"execute\":\"input-send-event\",\"arguments\":{\"events\":[%s]}}\n", p);
	else sprintf(b, "{\"execute\":\"input-send-event\",\"arguments\":{\"events\":[%s,{\"type\":\"btn\",\"data\":{\"button\":\"left\",\"down\":%s}}]}}\n", p, btn ? "true" : "false");
	cmd(b);
}
static void key(int code, int down)	/* code: Linux key code, the same as QEMU's numbers up to F12 */
{
	static const struct { int linux_code; const char *name; } ext[] = { { 96, "kp_enter" }, { 97, "ctrl_r" }, { 100, "alt_r" }, { 102, "home" }, { 103, "up" },
		{ 104, "pgup" }, { 105, "left" }, { 106, "right" }, { 107, "end" }, { 108, "down" }, { 109, "pgdn" }, { 110, "insert" }, { 111, "delete" } };
	char k[80] = "", b[300];
	if (code > 0 && code <= 88) sprintf(k, "{\"type\":\"number\",\"data\":%d}", code);
	for (unsigned i = 0; i < sizeof(ext) / sizeof(*ext); i++) if (ext[i].linux_code == code) sprintf(k, "{\"type\":\"qcode\",\"data\":\"%s\"}", ext[i].name);
	if (!*k) return;
	sprintf(b, "{\"execute\":\"input-send-event\",\"arguments\":{\"events\":[{\"type\":\"key\",\"data\":{\"down\":%s,\"key\":%s}}]}}\n", down ? "true" : "false", k);
	cmd(b);
}
static uint64_t sum(const uint32_t *p)
{
	uint64_t h = 1; const uint64_t *a = (const void *)p;
	for (size_t i = 0; i < (size_t)W * H / 2; i++) h = (h ^ a[i]) * 0x9E3779B97F4A7C15ull;
	return h;
}
static uint32_t *out; static int ow, oh; static int *x0; static uint8_t *xf;
static void size(int w, int h)
{
	ow = w; oh = h; out = realloc(out, (size_t)w * h * 4); x0 = realloc(x0, w * sizeof(*x0)); xf = realloc(xf, w);
	for (int x = 0; x < w; x++) { double s = (x + .5) * W / w - .5; if (s < 0) s = 0; if (s > W - 1.01) s = W - 1.01; x0[x] = s; xf[x] = (s - x0[x]) * 255; }
}
static void scale(const uint32_t *in)	/* smooth down-scaling, and R and B change places */
{
	for (int y = 0; y < oh; y++) {
		double s = (y + .5) * H / oh - .5; if (s < 0) s = 0; if (s > H - 1.01) s = H - 1.01;
		int yi = s; uint32_t fy = (s - yi) * 255; const uint32_t *a = in + yi * W, *b = a + W; uint32_t *o = out + y * ow;
		for (int x = 0; x < ow; x++) {
			int i = x0[x]; uint32_t fx = xf[x], w11 = fx * fy >> 8, w10 = fx - w11, w01 = fy - w11, w00 = 256 - fx - fy + w11;
			uint32_t rb = ((a[i] & 0xff00ff) * w00 + (a[i + 1] & 0xff00ff) * w10 + (b[i] & 0xff00ff) * w01 + (b[i + 1] & 0xff00ff) * w11) >> 8 & 0xff00ff;
			uint32_t g = ((a[i] >> 8 & 0xff) * w00 + (a[i + 1] >> 8 & 0xff) * w10 + (b[i] >> 8 & 0xff) * w01 + (b[i + 1] >> 8 & 0xff) * w11) & 0xff00;
			o[x] = (rb & 0xff) << 16 | g | rb >> 16;
		}
	}
}
int main(int c, char **v)
{
	if (c < 4) return 1;
	size_t off = strtoul(v[2], 0, 0), len = ((size_t)W * H * 8 + 4095) & ~4095ul;
	int f = -1; double t0 = now();
	while ((f = open(v[1], O_RDONLY)) < 0 || lseek(f, 0, SEEK_END) < (off_t)(off + len + 4096)) { if (f >= 0) close(f); if (now() - t0 > 15) { fprintf(stderr, "QEMU did not start\n"); return 1; } usleep(100000); }
	const uint8_t *m = mmap(0, len + 4096, PROT_READ, MAP_SHARED, f, off); if (m == MAP_FAILED) { perror("mmap"); return 1; }
	struct sockaddr_un a = { .sun_family = AF_UNIX }; strncpy(a.sun_path, v[3], sizeof(a.sun_path) - 1);
	for (;;) { q = socket(AF_UNIX, SOCK_STREAM, 0); if (!connect(q, (void *)&a, sizeof(a))) break; close(q); if (now() - t0 > 15) { perror("QEMU"); return 1; } usleep(100000); }
	cmd("{\"execute\":\"qmp_capabilities\"}\n");
	Display *d = XOpenDisplay(0); if (!d) { fprintf(stderr, "no display\n"); return 1; }
	int sc = DefaultScreen(d), h = DisplayHeight(d, sc) - 160; if (h > H) h = H; if (h < 400) h = 400; int w = h * W / H;
	Window win = XCreateSimpleWindow(d, RootWindow(d, sc), 0, 0, w, h, 0, 0, BlackPixel(d, sc));
	XStoreName(d, win, "Android 10 - Kindle Paperwhite 5");
	XSizeHints *sh = XAllocSizeHints(); sh->flags = PAspect | PMinSize; sh->min_aspect.x = sh->max_aspect.x = W; sh->min_aspect.y = sh->max_aspect.y = H; sh->min_width = 300; sh->min_height = 400; XSetWMNormalHints(d, win, sh);
	Atom del = XInternAtom(d, "WM_DELETE_WINDOW", 0); XSetWMProtocols(d, win, &del, 1);
	XSelectInput(d, win, ExposureMask | StructureNotifyMask | ButtonPressMask | ButtonReleaseMask | PointerMotionMask | KeyPressMask | KeyReleaseMask);
	XMapWindow(d, win); GC gc = XCreateGC(d, win, 0, 0); size(w, h);
	uint64_t old = 0; int redraw = 1, down = 0; double next = 0;
	for (;;) {
		struct pollfd p[2] = { { ConnectionNumber(d), POLLIN }, { q, POLLIN } };
		if (!XPending(d)) poll(p, 2, 15);
		if (p[1].revents) { char b[4096]; if (read(q, b, sizeof(b)) <= 0) return 0; }
		int mx = -1, my = 0;
		while (XPending(d)) {
			XEvent e; XNextEvent(d, &e);
			if (e.type == MotionNotify) { mx = e.xmotion.x; my = e.xmotion.y; continue; }
			if (mx >= 0 && down) mouse(mx, my, w, h, -1);
			mx = -1;
			if (e.type == Expose) redraw = 1;
			else if (e.type == ConfigureNotify && (e.xconfigure.width != w || e.xconfigure.height != h)) { w = e.xconfigure.width; h = e.xconfigure.height; size(w, h); redraw = 1; }
			else if (e.type == ButtonPress && e.xbutton.button == 1) { down = 1; mouse(e.xbutton.x, e.xbutton.y, w, h, -1); mouse(e.xbutton.x, e.xbutton.y, w, h, 1); }
			else if (e.type == ButtonRelease && e.xbutton.button == 1) { down = 0; mouse(e.xbutton.x, e.xbutton.y, w, h, 0); }
			else if (e.type == KeyPress || e.type == KeyRelease) key(e.xkey.keycode - 8, e.type == KeyPress);
			else if (e.type == ClientMessage && (Atom)e.xclient.data.l[0] == del) { cmd("{\"execute\":\"quit\"}\n"); usleep(300000); return 0; }
		}
		if (mx >= 0 && down) mouse(mx, my, w, h, -1);
		if (now() < next && !redraw) continue;
		next = now() + 1 / 30.;
		uint32_t line = *(volatile uint32_t *)(m + len); if (line > H) line = 0;
		const uint32_t *in = (const uint32_t *)m + (size_t)line * W;
		uint64_t s = sum(in); if (s == old && !redraw) continue;
		old = s; redraw = 0; scale(in);
		XImage *i = XCreateImage(d, DefaultVisual(d, sc), DefaultDepth(d, sc), ZPixmap, 0, (char *)out, ow, oh, 32, 0);
		XPutImage(d, win, gc, i, 0, 0, 0, 0, ow, oh); i->data = 0; XDestroyImage(i); XSync(d, 0);
	}
}
