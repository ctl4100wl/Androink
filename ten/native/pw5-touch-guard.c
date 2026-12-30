/*
 * pw5-touch-guard: the Kindle's touch chip sometimes reports a finger that is not there and never
 * lifts. Android then ignores every real touch. When a finger has not moved for 12 seconds, put the
 * chip to sleep and wake it, as the Kindle does itself (/proc/touch), which also lifts the finger.
 */
#include <fcntl.h>
#include <linux/input.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <time.h>
#include <unistd.h>

#define SLOTS 32
#define EVERY 3		/* seconds between looks */
#define STILL 15	/* seconds without moving - increased from 12 to reduce false resets */
#define NEAR 4		/* pixels that count as not moving */

static int get(int fd, int code, int *v)
{
	v[0] = code;
	return ioctl(fd, EVIOCGMTSLOTS((SLOTS + 1) * sizeof(int)), v);
}

static int tell(const char *s)
{
	int fd = open("/proc/touch", O_WRONLY | O_CLOEXEC);
	if (fd < 0) return -1;
	ssize_t n = write(fd, s, strlen(s) + 1);
	close(fd);
	return n > 0 ? 0 : -1;
}

int main(int argc, char **argv)
{
	int id[SLOTS + 1], x[SLOTS + 1], y[SLOTS + 1], oid[SLOTS], ox[SLOTS], oy[SLOTS], still[SLOTS] = { 0 };
	int fd = open(argc > 1 ? argv[1] : "/dev/input/event1", O_RDONLY | O_CLOEXEC);
	if (fd < 0) { perror("pw5-touch-guard"); return 1; }
	memset(oid, -1, sizeof(oid));
	memset(ox, 0, sizeof(ox));
	memset(oy, 0, sizeof(oy));
	for (;; sleep(EVERY)) {
		if (get(fd, ABS_MT_TRACKING_ID, id) < 0 || get(fd, ABS_MT_POSITION_X, x) < 0 ||
		    get(fd, ABS_MT_POSITION_Y, y) < 0) { perror("pw5-touch-guard"); return 1; }
		for (int s = 0; s < SLOTS; s++) {
			int now = id[s + 1], px = x[s + 1], py = y[s + 1];
			if (now >= 0 && now == oid[s] && abs(px - ox[s]) <= NEAR && abs(py - oy[s]) <= NEAR) {
				still[s] += EVERY;
			} else {
				still[s] = 0;
				oid[s] = now; ox[s] = px; oy[s] = py;
			}
			if (still[s] < STILL) continue;
			time_t t = time(NULL);
			int ok = -1, slept = tell("lock");
			sleep(1);
			/* also when "lock" failed: never leave the chip asleep */
			for (int i = 0; i < 10 && (ok = tell("unlock")); i++) sleep(1);
			fprintf(stderr, "pw5-touch-guard: %.8s finger stuck at %d,%d: %s\n", ctime(&t) + 11, px, py,
			        slept || ok ? "reset FAILED" : "touch chip reset");
			memset(still, 0, sizeof(still));
			memset(oid, -1, sizeof(oid));
			break;
		}
	}
}
