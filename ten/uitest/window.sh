#!/bin/bash
# Android 10 in a window you can click in. Separate from qemu/: own copy of the image, own overlay.
#   ./window.sh        start from the state you left (first time: from the built image)
#   ./window.sh fresh  start over with the newest dist/android10-pw5.ext4
# Mouse = finger, keyboard types. Stop it by closing the window. Root shell: ../qemu/guest.py is for the other one.
cd "$(dirname "$0")" || exit 1
Q=$PWD/../../oreo/qemu
if pgrep -f "file=$PWD/overlay.qcow2" >/dev/null; then echo "The window is already open"; exit 1; fi
if [ "$1" = fresh ] || [ ! -f overlay.qcow2 ]; then
  cp --sparse=always ../dist/android10-pw5.ext4 image.ext4 || exit 1
  qemu-img create -q -f qcow2 -b "$PWD/image.ext4" -F raw overlay.qcow2 || exit 1
fi
sed "s|mod_vfb_pw5/vfb_pw5.ko|$PWD/mod/vfb_pw5.ko|; s| guest_init | $Q/guest_init |; s| mod_ashmem| $Q/mod_ashmem|" "$Q/initrd.list" > initrd.list
"$Q/out/usr/gen_init_cpio" initrd.list | gzip > initrd.gz
[ -f shot.raw ] || truncate -s 64M shot.raw
rm -f shell.sock monitor.sock
# Linux gets the Kindle's 474 MB; the rest holds the picture
R=/dev/shm/pw5-$(basename "$PWD").ram; rm -f "$R" qmp.sock; trap 'rm -f "$R"' EXIT
qemu-system-arm -name "Android 10 - Kindle Paperwhite 5" -M virt,gic-version=2,highmem=off -global virtio-mmio.force-legacy=false -cpu max -smp 2 -m 512 -M memory-backend=ram -object memory-backend-file,id=ram,size=512M,mem-path="$R",share=on -accel tcg,thread=multi \
  -kernel "$Q/out/arch/arm/boot/zImage" -initrd initrd.gz -append "console=ttyAMA0 printk.time=1 loglevel=5 panic=5 mem=474M pw5anim" \
  -drive if=none,id=b,file=shot.raw,format=raw,cache=unsafe -device virtio-blk-device,drive=b \
  -drive "if=none,id=a,file=$PWD/overlay.qcow2,format=qcow2,cache=unsafe" -device virtio-blk-device,drive=a \
  -netdev user,id=n -device virtio-net-device,netdev=n -device virtio-rng-device \
  -device virtio-tablet-device -device virtio-keyboard-device \
  -device virtio-serial-device -chardev socket,id=s,path=shell.sock,server=on,wait=off -device virtconsole,chardev=s \
  -monitor unix:monitor.sock,server,nowait -qmp unix:qmp.sock,server,nowait -qmp unix:qmp2.sock,server,nowait -display none -no-reboot -serial file:console.log &
[ -x view ] && [ view -nt view.c ] || gcc -O3 -march=native -o view view.c -lX11 || exit 1
[ "$DISP" = none ] || ./view "$R" $((474 << 20)) qmp.sock
wait
