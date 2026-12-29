# Generic ION from the 5.18.1 kernel source, system heap only
ccflags-y += -I$(src)
ion_pw5-y := main.o ion.o ion-ioctl.o ion_heap.o ion_page_pool.o ion_system_heap.o
obj-m += ion_pw5.o

KDIR ?= $(CURDIR)/../../kernel
ARCH ?= arm
CROSS_COMPILE ?= $(CURDIR)/../../tools/gcc-arm-8.3/bin/arm-linux-gnueabihf-

all:
	$(MAKE) -C $(KDIR) M=$(CURDIR) ARCH=$(ARCH) CROSS_COMPILE=$(CROSS_COMPILE) KCFLAGS="-Wno-attribute-alias -Wno-stringop-overflow -Wno-stringop-truncation -Wno-packed-not-aligned -Wno-array-bounds -Wno-error" modules

clean:
	$(MAKE) -C $(KDIR) M=$(CURDIR) ARCH=$(ARCH) CROSS_COMPILE=$(CROSS_COMPILE) clean
