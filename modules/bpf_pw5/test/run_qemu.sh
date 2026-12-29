#!/bin/bash
# Build the module for the QEMU kernel (Kindle source, PC board) and run bpftest as its only program
cd "$(dirname "$0")" || exit 1
P=$(cd ../../.. && pwd); Q=$P/oreo/qemu; X=$P/tools/gcc-arm-8.3/bin/arm-linux-gnueabihf-
rm -rf mod && mkdir mod && cp ../*.[ch] ../Makefile mod/
make -C "$Q/kernel" O="$Q/out" M="$PWD/mod" ARCH=arm CROSS_COMPILE="$X" KCFLAGS=-Wno-error modules 2>&1 | grep -E "error|WARNING|\*\*\*"
"${X}gcc" -static -O2 -Wall -Wno-misleading-indentation -o bpftest bpftest.c || exit 1
[ -f netd.o ] || ./build_netd_o.sh || exit 1
printf '%s\n' 'dir /dev 0755 0 0' 'nod /dev/console 0600 0 0 c 5 1' "file /init bpftest 0755 0 0" "file /bpf_pw5.ko mod/bpf_pw5.ko 0644 0 0" "file /netd.o netd.o 0644 0 0" > list
"$Q/out/usr/gen_init_cpio" list | gzip > initrd.gz
timeout 150 qemu-system-arm -M virt,gic-version=2,highmem=off -cpu max -smp 2 -m 256 -kernel "$Q/out/arch/arm/boot/zImage" -initrd initrd.gz \
  -append "console=ttyAMA0 loglevel=6 panic=3 $APPEND" -display none -no-reboot -serial stdio </dev/null | tee test.log | grep -vE "^\[ +0\.|^Booting"
