# CONFIG_BPF_SYSCALL opens the declarations in linux/bpf.h. On this kernel the only structure it
# changes is perf_event, which nothing here touches.
ccflags-y += -I$(src) -DCONFIG_BPF_SYSCALL=1
obj-m += bpf_pw5.o
bpf_pw5-y := main.o syscall.o verifier.o inode.o helpers.o hashtab.o arraymap.o percpu_freelist.o compat.o

KDIR ?= $(CURDIR)/../../kernel
ARCH ?= arm
CROSS_COMPILE ?= $(CURDIR)/../../tools/gcc-arm-8.3/bin/arm-linux-gnueabihf-

all:
	$(MAKE) -C $(KDIR) M=$(CURDIR) ARCH=$(ARCH) CROSS_COMPILE=$(CROSS_COMPILE) KCFLAGS="-Wno-attribute-alias -Wno-stringop-overflow -Wno-stringop-truncation -Wno-packed-not-aligned -Wno-array-bounds -Wno-error" modules

clean:
	$(MAKE) -C $(KDIR) M=$(CURDIR) ARCH=$(ARCH) CROSS_COMPILE=$(CROSS_COMPILE) clean
