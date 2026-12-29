#!/bin/bash
# Rebuild ashmem_linux.ko and vfb_pw5.ko against a Kindle PW5 4.9.77-lab126 kernel tree
# (gplrelease/linux-4.9.tar.gz inside Amazon's Kindle_src_5.18.1 archive).
#
# Usage:
#   ./build_modules.sh [path/to/kernel] [path/to/device_config]

set -euo pipefail

ROOT_DIR="$(cd "$(dirname "$0")/.." && pwd)"
KDIR="${1:-$ROOT_DIR/kernel}"
DEVICE_CONFIG="${2:-}"
CROSS_COMPILE="${CROSS_COMPILE:-$ROOT_DIR/tools/gcc-arm-8.3/bin/arm-linux-gnueabihf-}"
JOBS="$(nproc)"

if [ -n "$DEVICE_CONFIG" ]; then
    echo "Applying custom kernel config: $DEVICE_CONFIG"
    if [[ "$DEVICE_CONFIG" == *.gz ]]; then
        gzip -dc "$DEVICE_CONFIG" > "$KDIR/.config"
    else
        cp "$DEVICE_CONFIG" "$KDIR/.config"
    fi
    make -C "$KDIR" ARCH=arm CROSS_COMPILE="$CROSS_COMPILE" HOSTCFLAGS="-fcommon" olddefconfig
elif [ ! -f "$KDIR/.config" ]; then
    make -C "$KDIR" ARCH=arm CROSS_COMPILE="$CROSS_COMPILE" HOSTCFLAGS="-fcommon" mt8110-bellatrix_defconfig
fi

echo "Preparing kernel tree and Module.symvers..."
make -C "$KDIR" ARCH=arm CROSS_COMPILE="$CROSS_COMPILE" HOSTCFLAGS="-fcommon" KCFLAGS="-Wno-attribute-alias -Wno-stringop-overflow -Wno-stringop-truncation -Wno-packed-not-aligned -Wno-array-bounds -Wno-error -I$KDIR/drivers/devfreq" -j"$JOBS" modules_prepare
if [ ! -f "$KDIR/Module.symvers" ]; then
    echo "Building vmlinux + modules to generate authentic MODVERSIONS CRCs..."
    make -C "$KDIR" ARCH=arm CROSS_COMPILE="$CROSS_COMPILE" HOSTCFLAGS="-fcommon" KCFLAGS="-Wno-attribute-alias -Wno-stringop-overflow -Wno-stringop-truncation -Wno-packed-not-aligned -Wno-array-bounds -Wno-error -I$KDIR/drivers/devfreq" -j"$JOBS" vmlinux modules
fi

echo "Building ashmem_linux.ko (zero kallsyms dependency)..."
make -C "$ROOT_DIR/modules/ashmem_pw5" KDIR="$KDIR" CROSS_COMPILE="$CROSS_COMPILE" all
cp "$ROOT_DIR/modules/ashmem_pw5/ashmem_linux.ko" "$ROOT_DIR/dist/ashmem_linux.ko"

echo "Building vfb_pw5.ko (virtual RGBA8888 framebuffer for SurfaceFlinger)..."
make -C "$ROOT_DIR/modules/vfb_pw5" KDIR="$KDIR" CROSS_COMPILE="$CROSS_COMPILE" all
cp "$ROOT_DIR/modules/vfb_pw5/vfb_pw5.ko" "$ROOT_DIR/dist/vfb_pw5.ko"


echo "Building bpf_pw5.ko and ion_pw5.ko (optional, for later Android 10 work; the image does not use them)..."
for m in bpf_pw5 ion_pw5; do
    make -C "$ROOT_DIR/modules/$m" KDIR="$KDIR" CROSS_COMPILE="$CROSS_COMPILE" all
    "${CROSS_COMPILE}strip" -g -o "$ROOT_DIR/dist/$m.ko" "$ROOT_DIR/modules/$m/$m.ko"
done

echo "Done. Modules copied to $ROOT_DIR/dist/."
