CROSS_COMPILE ?= $(CURDIR)/../tools/gcc-arm-8.3/bin/arm-linux-gnueabihf-
CC := $(CROSS_COMPILE)gcc
CFLAGS := -static -O2 -Wall -Wextra

all: pw5-prop-init

pw5-prop-init: pw5-prop-init.c
	$(CC) $(CFLAGS) -o $@ $<

selftest: pw5-prop-init.c
	gcc -O2 -Wall -Wextra -o pw5-prop-init-host pw5-prop-init.c
	./pw5-prop-init-host --selftest --file /tmp/test_props --load ../aosp/rootfs/default.prop --load ../aosp/rootfs/system/build.prop
	rm -f /tmp/test_props pw5-prop-init-host

clean:
	rm -f pw5-prop-init pw5-prop-init-host
