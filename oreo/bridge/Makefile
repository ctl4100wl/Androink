CROSS_COMPILE ?= $(CURDIR)/../../tools/gcc-arm-8.3/bin/arm-linux-gnueabihf-
CC := $(CROSS_COMPILE)gcc
CFLAGS := -static -O3 -mcpu=cortex-a53 -mfpu=neon -Wall -Wextra -s -pthread
KDC := ../../kdc
KDC_SRC := $(addprefix $(KDC)/src/,kdc.c kdc_plan.c kdc_dev.c kdc_wfm.c kdc_stream.c)

all: pw5-eink-bridge

pw5-eink-bridge: pw5-eink-bridge.c $(KDC_SRC) $(wildcard $(KDC)/include/*.h $(KDC)/src/*.h)
	$(CC) $(CFLAGS) -std=gnu11 -ffast-math -Wno-unused-parameter -I$(KDC)/include -I$(KDC)/src -o $@ $(filter %.c,$^) -lm

clean:
	rm -f pw5-eink-bridge
