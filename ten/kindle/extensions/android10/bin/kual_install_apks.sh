#!/bin/sh
# Batch install all APKs in /mnt/us/android10/apks/ into the running chroot.

ANDROID_DIR="${ANDROID_DIR:-/mnt/us/android10}"
APK_DIR="$ANDROID_DIR/apks"
LOG="$ANDROID_DIR/install.log"

mkdir -p "$APK_DIR"

say() {
    echo "$1" | tee -a "$LOG"
    # While Android runs, the screen is Android's: writing on it only leaves stray text
    mountpoint -q /tmp/android && return 0
    command -v eips >/dev/null 2>&1 && eips 2 "$2" "$1" || true
}

: > "$LOG"
if [ ! -x "$ANDROID_DIR/install_apk.sh" ]; then
    say "ERROR: Missing $ANDROID_DIR/install_apk.sh" 2
    exit 1
fi

if ! mountpoint -q /tmp/android; then
    say "APKs in $APK_DIR install by themselves" 2
    say "the next time Android starts." 3
    exit 0
fi

COUNT=0
ROW=2
for apk in "$APK_DIR"/*.apk; do
    [ -f "$apk" ] || continue
    COUNT=$((COUNT + 1))
    BASE="$(basename "$apk")"
    say "Installing: $BASE" "$ROW"
    if "$ANDROID_DIR/install_apk.sh" "$apk" >>"$LOG" 2>&1; then
        say "OK: $BASE" "$((ROW + 1))"
    else
        say "FAIL: $BASE (see install.log)" "$((ROW + 1))"
    fi
    ROW=$((ROW + 2))
done

if [ "$COUNT" -eq 0 ]; then
    say "No .apk files in $APK_DIR" 2
fi

exit 0
