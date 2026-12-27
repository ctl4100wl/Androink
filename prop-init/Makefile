CROSS_COMPILE ?= $(CURDIR)/../tools/gcc-arm-8.3/bin/arm-linux-gnueabihf-
CC := $(CROSS_COMPILE)gcc
CFLAGS := -static -O2 -Wall -Wextra -s
BINS := pw5-prop-init pw5-sock-exec pw5-daemon-stub pw5-dnsproxy

all: $(BINS)

%: %.c
	$(CC) $(CFLAGS) -o $@ $<

install: all
	install -m 0755 $(BINS) ../dist/

clean:
	rm -f $(BINS)
