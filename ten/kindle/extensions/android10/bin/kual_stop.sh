#!/bin/sh
# Detached KUAL stopper for Android 10 chroot on Kindle PW5.

ANDROID_DIR="${ANDROID_DIR:-/mnt/us/android10}"
LOG="$ANDROID_DIR/stop.log"

mkdir -p "$ANDROID_DIR"

if [ ! -x "$ANDROID_DIR/stop_android.sh" ]; then
    command -v eips >/dev/null 2>&1 && eips 2 2 "ERROR: Missing $ANDROID_DIR/stop_android.sh" || true
    exit 1
fi

command -v eips >/dev/null 2>&1 && eips 2 2 "Stopping Android 10 & restoring Kindle..." || true

if command -v setsid >/dev/null 2>&1; then
    nohup setsid "$ANDROID_DIR/stop_android.sh" </dev/null >"$LOG" 2>&1 &
else
    nohup "$ANDROID_DIR/stop_android.sh" </dev/null >"$LOG" 2>&1 &
fi

exit 0
