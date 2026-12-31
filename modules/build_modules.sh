#!/bin/bash
# Rebuild out-of-tree ashmem_linux.ko (and optionally binder_linux.ko if
# CONFIG_KALLSYMS=y is enabled in your kernel config) against a Kindle PW5
# 4.9.77-lab126 kernel tree.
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

echo "Building bpf_pw5.ko (eBPF for the Android 10 port, see modules/bpf_pw5/README.md)..."
make -C "$ROOT_DIR/modules/bpf_pw5" KDIR="$KDIR" CROSS_COMPILE="$CROSS_COMPILE" all
"${CROSS_COMPILE}strip" -g -o "$ROOT_DIR/dist/bpf_pw5.ko" "$ROOT_DIR/modules/bpf_pw5/bpf_pw5.ko"

echo "Building ion_pw5.ko (/dev/ion for Android 10's newer codecs)..."
make -C "$ROOT_DIR/modules/ion_pw5" KDIR="$KDIR" CROSS_COMPILE="$CROSS_COMPILE" all
"${CROSS_COMPILE}strip" -g -o "$ROOT_DIR/dist/ion_pw5.ko" "$ROOT_DIR/modules/ion_pw5/ion_pw5.ko"

if grep -q '^CONFIG_KALLSYMS=y' "$KDIR/.config"; then
    echo "CONFIG_KALLSYMS=y detected: building optional anbox binder_linux.ko..."
    make -C "$KDIR" M="$ROOT_DIR/modules/anbox-modules/binder" ARCH=arm CROSS_COMPILE="$CROSS_COMPILE" KCFLAGS="-Wno-attribute-alias -Wno-error" modules
    cp "$ROOT_DIR/modules/anbox-modules/binder/binder_linux.ko" "$ROOT_DIR/dist/binder_linux.ko"
else
    echo "Note: CONFIG_KALLSYMS is disabled in $KDIR/.config (matching stock bellatrix)."
    echo "Stock PW5 mt8110-bellatrix_defconfig already enables CONFIG_ANDROID_BINDER_IPC=y built-in."
fi

echo "Done. Modules copied to $ROOT_DIR/dist/."
