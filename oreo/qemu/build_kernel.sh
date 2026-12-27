#!/bin/bash
# Kindle kernel source, built for QEMU's "virt" board. Test only: never goes to the Kindle.
cd "$(dirname "$0")" || exit 1
R=$PWD/../host/root; export PATH=$R/usr/bin:$PATH LD_LIBRARY_PATH=$R/usr/lib/x86_64-linux-gnu
M="make -C kernel O=$PWD/out ARCH=arm CROSS_COMPILE=$PWD/../../tools/gcc-arm-8.3/bin/arm-linux-gnueabihf- HOSTCFLAGS=-fcommon KCFLAGS=-Wno-error"
mkdir -p out
[ -f kernel/scripts/kconfig/Makefile ] || exit 1
$M KCONFIG_ALLCONFIG=$PWD/virt.fragment allnoconfig || exit 1
$M -j6 zImage modules || exit 1
for m in vfb_pw5 ashmem_pw5; do
    rm -rf mod_$m; cp -r ../../modules/$m mod_$m; (cd mod_$m && rm -f *.o *.ko *.mod.c .*.cmd)
    $M M=$PWD/mod_$m modules || exit 1
done
