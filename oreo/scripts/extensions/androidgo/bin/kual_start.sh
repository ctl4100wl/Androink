#!/bin/sh
# Detached KUAL launcher for Android Go 8.1 chroot on Kindle PW5.
# Waits 2s so KUAL can exit cleanly before lab126_gui/framework are stopped.

ANDROID_DIR="${ANDROID_DIR:-/mnt/us/androidgo}"
LOG="$ANDROID_DIR/start.log"

mkdir -p "$ANDROID_DIR"

if [ ! -x "$ANDROID_DIR/start_android.sh" ]; then
    command -v eips >/dev/null 2>&1 && eips 2 2 "ERROR: Missing $ANDROID_DIR/start_android.sh" || true
    exit 1
fi

command -v eips >/dev/null 2>&1 && eips 2 2 "Starting AndroidGo (killing framework)..." || true

LAUNCH_CMD="sleep 2; ANDROID_NONINTERACTIVE=1 exec '$ANDROID_DIR/start_android.sh'"

if command -v setsid >/dev/null 2>&1; then
    nohup setsid sh -c "$LAUNCH_CMD" </dev/null >"$LOG" 2>&1 &
else
    nohup sh -c "$LAUNCH_CMD" </dev/null >"$LOG" 2>&1 &
fi

exit 0
