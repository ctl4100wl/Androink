#!/bin/bash
cd "$(dirname "$0")" || exit 1
../../tools/gcc-arm-8.3/bin/arm-linux-gnueabihf-gcc -static -O2 -Wall -o guest_init guest_init.c || exit 1
cat > initrd.list <<L
dir /dev 0755 0 0
dir /proc 0755 0 0
dir /sys 0755 0 0
dir /android 0755 0 0
nod /dev/console 0600 0 0 c 5 1
file /init guest_init 0755 0 0
file /ashmem_linux.ko mod_ashmem_pw5/ashmem_linux.ko 0644 0 0
file /vfb_pw5.ko mod_vfb_pw5/vfb_pw5.ko 0644 0 0
L
out/usr/gen_init_cpio initrd.list | gzip > initrd.gz; ls -la initrd.gz
