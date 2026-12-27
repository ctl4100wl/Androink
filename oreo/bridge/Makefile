CROSS_COMPILE ?= $(CURDIR)/../../tools/gcc-arm-8.3/bin/arm-linux-gnueabihf-
CC := $(CROSS_COMPILE)gcc
CFLAGS := -static -O3 -mcpu=cortex-a53 -mfpu=neon -Wall -Wextra -s -pthread

all: pw5-eink-bridge

pw5-eink-bridge: pw5-eink-bridge.c
	$(CC) $(CFLAGS) -o $@ $<

clean:
	rm -f pw5-eink-bridge
