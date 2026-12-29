#!/bin/sh
# Install an APK into the running Android chroot on Kindle PW5.

set -eu

if [ $# -lt 1 ]; then
    echo "Usage: $0 /path/to/app.apk"
    exit 1
fi

APK="$1"
MNT="/tmp/android"

if [ ! -f "$APK" ]; then
    echo "ERROR: APK not found: $APK"
    exit 1
fi

if ! mountpoint -q "$MNT" 2>/dev/null; then
    echo "ERROR: Android chroot is not mounted at $MNT. Run start_android.sh first."
    exit 1
fi

TMPNAME="pw5-install.apk"
mkdir -p "$MNT/data/local/tmp"
cp "$APK" "$MNT/data/local/tmp/$TMPNAME"
chmod 0644 "$MNT/data/local/tmp/$TMPNAME"

echo "Installing $(basename "$APK") via Android PackageManager..."
# The image says which environment it needs (8.1: pw5-env.sh, 5.1: the init script itself)
if [ -f "$MNT/system/etc/pw5-env.sh" ]; then
    OUT="$(LD_LIBRARY_PATH= chroot "$MNT" /system/bin/sh -c \
        ". /system/etc/pw5-env.sh; pm install -r /data/local/tmp/$TMPNAME" 2>&1)" || true
else
    BCP="$(sed -n 's/^export BOOTCLASSPATH=//p' "$MNT/sbin/android-chroot-init.sh")"
    OUT="$(PATH=/sbin:/system/bin:/system/xbin:/usr/sbin:/usr/bin:/bin ANDROID_ROOT=/system ANDROID_DATA=/data \
        LD_LIBRARY_PATH= BOOTCLASSPATH="$BCP" \
        chroot "$MNT" /system/bin/sh /system/bin/pm install -r "/data/local/tmp/$TMPNAME" 2>&1)" || true
fi
rm -f "$MNT/data/local/tmp/$TMPNAME"
echo "$OUT"
# pm exits 0 even when the install fails
case "$OUT" in
    *Success*) exit 0 ;;
    *) exit 1 ;;
esac
