#!/bin/sh
# Write Android 5.1 chroot / kernel / RAM status to status.log and brief eips output.

ANDROID_DIR="${ANDROID_DIR:-/mnt/us/android}"
LOG="$ANDROID_DIR/status.log"
MNT="/tmp/android"

mkdir -p "$ANDROID_DIR"

KERNEL="$(uname -r)"
MEM_FREE="$(free -m 2>/dev/null | awk '/Mem:/{print $4 "MB free / " $2 "MB"}' || echo "n/a")"
SWAP_INFO="$(free -m 2>/dev/null | awk '/Swap:/{print $3 "MB used / " $2 "MB"}' || echo "n/a")"
[ -c /dev/ashmem ] && ASHMEM="OK" || ASHMEM="MISSING"
[ -c /dev/binder ] && BINDER="OK" || BINDER="MISSING"
mountpoint -q "$MNT" 2>/dev/null && MOUNTED="YES" || MOUNTED="NO"

{
    echo "=== Android 5.1 PoC Status ==="
    date 2>/dev/null || true
    echo "Kernel: $KERNEL"
    echo "RAM:    $MEM_FREE"
    echo "Swap:   $SWAP_INFO"
    echo "Ashmem: $ASHMEM (/dev/ashmem)"
    echo "Binder: $BINDER (/dev/binder)"
    echo "Chroot: $MOUNTED ($MNT)"
    echo "--- free -m ---"
    free -m 2>/dev/null || true
} > "$LOG"

if command -v eips >/dev/null 2>&1; then
    eips 2 2 "Kernel: $KERNEL"
    eips 2 3 "RAM: $MEM_FREE | Swap: $SWAP_INFO"
    eips 2 4 "ashmem:$ASHMEM binder:$BINDER chroot:$MOUNTED"
    eips 2 5 "Full log: $LOG"
fi

exit 0
