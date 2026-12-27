#!/bin/bash
# Boot dist/android81-pw5.ext4 on the PC with the Kindle's memory size. A throwaway overlay keeps
# the image itself unchanged. Console: console.log. Root shell: guest.py "command"
cd "$(dirname "$0")" || exit 1
IMG=${IMG:-$PWD/../dist/android81-pw5.ext4}
[ -n "$KEEP" ] && [ -f overlay.qcow2 ] || qemu-img create -q -f qcow2 -b "$IMG" -F raw overlay.qcow2
[ -f shot.raw ] || truncate -s 64M shot.raw
rm -f shell.sock
exec qemu-system-arm -M virt,gic-version=2,highmem=off -cpu max -smp 2 -m ${MEM:-474} -accel tcg,thread=multi \
  -kernel out/arch/arm/boot/zImage -initrd initrd.gz -append "console=ttyAMA0 printk.time=1 loglevel=5 panic=5 $APPEND" \
  -drive if=none,id=b,file=shot.raw,format=raw,cache=unsafe -device virtio-blk-device,drive=b \
  -drive if=none,id=a,file=overlay.qcow2,format=qcow2,cache=unsafe -device virtio-blk-device,drive=a \
  -netdev user,id=n -device virtio-net-device,netdev=n -device virtio-rng-device \
  -device virtio-tablet-device \
  -device virtio-serial-device -chardev socket,id=s,path=shell.sock,server=on,wait=off -device virtconsole,chardev=s \
  -monitor unix:monitor.sock,server,nowait -display none -no-reboot -serial file:console.log
