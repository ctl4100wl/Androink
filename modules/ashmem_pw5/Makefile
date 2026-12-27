ccflags-y += -I$(src)
obj-m += ashmem_linux.o
ashmem_linux-y := ashmem.o

KDIR ?= $(CURDIR)/../../kernel
ARCH ?= arm
CROSS_COMPILE ?= $(CURDIR)/../../tools/gcc-arm-8.3/bin/arm-linux-gnueabihf-

all:
	$(MAKE) -C $(KDIR) M=$(CURDIR) ARCH=$(ARCH) CROSS_COMPILE=$(CROSS_COMPILE) KCFLAGS="-Wno-attribute-alias -Wno-stringop-overflow -Wno-stringop-truncation -Wno-packed-not-aligned -Wno-array-bounds -Wno-error" modules

clean:
	$(MAKE) -C $(KDIR) M=$(CURDIR) ARCH=$(ARCH) CROSS_COMPILE=$(CROSS_COMPILE) clean
