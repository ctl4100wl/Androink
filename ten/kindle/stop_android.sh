#!/bin/sh
# Stop the Android chroot (5.1, 8.1 or 10), unmount it cleanly, and restore the Kindle PW5 UI.
# Never touches networking (cmd, wifid, usbnet, iptables, routes).

set -u

ZRAM_FILE="/tmp/pw5-zram"
MNT="/tmp/android"
BRIDGE_PID_FILE="/tmp/pw5-eink-bridge.pid"
STOP_FLAG="/tmp/pw5-android-stopping"

# /tmp is a symlink to /var/tmp on the PW5: compare real paths or nothing ever matches.
REAL="$(readlink -f "$MNT" 2>/dev/null || true)"
CLEAN=1

android_pids() {
    [ -n "$REAL" ] || return 0
    for p in /proc/[0-9]*; do
        if [ "$(readlink "$p/root" 2>/dev/null)" = "$REAL" ]; then
            echo "${p#/proc/}"
        fi
    done
}

mounted() { grep -q " $REAL$1 " /proc/mounts; }

echo "=== Stopping Android Chroot ==="
: > "$STOP_FLAG"
# Stopped from the menu: keep the logs. After "Exit" start_android.sh has already saved them.
L=/mnt/us/android10/logs
if [ -d "$L" ] && [ ! -f "$L/logcat.txt" ] && [ -f "$MNT/data/boot.log" ]; then
    cp "$MNT/data/boot.log" "$MNT"/data/logcat.txt* "$L/" 2>/dev/null
    dmesg 2>/dev/null | tail -n 400 >"$L/dmesg.txt"
fi

# 1. Stop the E-Ink bridge
if [ -f "$BRIDGE_PID_FILE" ]; then
    BPID="$(cat "$BRIDGE_PID_FILE" 2>/dev/null || true)"
    if [ -n "$BPID" ] && grep -q pw5-eink-bridge "/proc/$BPID/cmdline" 2>/dev/null; then
        kill "$BPID" 2>/dev/null || true
        sleep 1
        kill -9 "$BPID" 2>/dev/null || true
    fi
    rm -f "$BRIDGE_PID_FILE"
fi

# 2. Kill exactly the processes that live inside the chroot
for pid in $(android_pids); do kill -TERM "$pid" 2>/dev/null || true; done
sleep 2
TRY=0
while [ -n "$(android_pids)" ] && [ "$TRY" -lt 10 ]; do
    for pid in $(android_pids); do kill -KILL "$pid" 2>/dev/null || true; done
    sleep 1
    TRY=$((TRY + 1))
done
if [ -n "$(android_pids)" ]; then
    echo "WARNING: still running in chroot: $(android_pids | tr '\n' ' ')"
    CLEAN=0
fi

# 3. Unmount. No lazy unmount: it would hide an image that is still in use, and
# mounting that image a second time corrupts it.
sync
if [ -n "$REAL" ]; then
    for sub in /mnt/runtime/full/emulated /mnt/runtime/write/emulated /mnt/runtime/read/emulated /mnt/runtime/default/emulated \
               /proc/sysrq-trigger /dev/shm /dev/pts /dev /sys /proc ""; do
        N=0
        while mounted "$sub" && [ "$N" -lt 5 ]; do
            umount "$REAL$sub" 2>/dev/null || sleep 1
            N=$((N + 1))
        done
        if mounted "$sub"; then
            echo "WARNING: could not unmount $REAL$sub"
            CLEAN=0
        fi
    done
fi

# 4. Detach the image and unload modules, only when nothing uses them any more
if [ "$CLEAN" = "1" ]; then
    for b in /sys/block/loop*/loop/backing_file; do
        [ -f "$b" ] || continue
        case "$(cat "$b" 2>/dev/null)" in
            */android51-pw5.ext[34]*|*/android81-pw5.ext4*|*/android10-pw[56].ext4*)
                n="${b#/sys/block/loop}"; n="${n%%/*}"
                losetup -d "/dev/loop/$n" 2>/dev/null || losetup -d "/dev/loop$n" 2>/dev/null || true
                ;;
        esac
    done
    # A loop device that is still attached still has the image open
    grep -q 'android\(51\|81\|10\)-pw[56]\.ext[34]' /sys/block/loop*/loop/backing_file 2>/dev/null && CLEAN=0
    rmmod vfb_pw5 2>/dev/null || true
    rmmod ashmem_linux 2>/dev/null || true
fi

if [ -f /tmp/pw5-minfree ]; then
    cat /tmp/pw5-minfree > /proc/sys/vm/min_free_kbytes 2>/dev/null
    rm -f /tmp/pw5-minfree
fi

# 5. Drop the zram start_android.sh added, if any (the Kindle's own zram swap is left alone)
if [ -f "$ZRAM_FILE" ]; then
    ZID="$(cat "$ZRAM_FILE")"
    if swapoff "/dev/zram$ZID" 2>/dev/null; then
        echo "$ZID" > /sys/class/zram-control/hot_remove 2>/dev/null || true
        rm -f "$ZRAM_FILE"
    fi
fi

# Allow USB drive mode again, but only once nothing has the image open: a PC
# writing to the partition at the same time would destroy it.
if [ "$CLEAN" = "1" ]; then
    sync
    kill -CONT $(pidof volumd 2>/dev/null) 2>/dev/null || true
else
    echo "WARNING: USB drive mode stays blocked until the Kindle is rebooted."
fi

# RESTORE_UI=0: leave the UI down between test runs (restarting it is heavy enough to
# drop USB networking). Run this script again without it to get the Kindle back.
if [ "${RESTORE_UI:-1}" = "0" ]; then
    echo "Stopped (clean=$CLEAN). Kindle UI left down."
    [ "$CLEAN" = "1" ]
    exit $?
fi

# 6. Restore the Kindle: normal sleep behaviour, then the UI. lab126_gui brings back
# kb, pillow, statusbar, kfxreader and kppmainapp by itself; webreader has to be started.
lipc-set-prop com.lab126.powerd preventScreenSaver 0 >/dev/null 2>&1 || true
echo "Restarting Kindle framework..."
command -v eips >/dev/null 2>&1 && eips -c >/dev/null 2>&1
for svc in x lab126_gui framework webreader; do
    start "$svc" >/dev/null 2>&1 || true
done

# The app manager was never stopped and still believes the app that launched Android (KUAL) is
# open, so nobody draws the home screen and it stays blank. Ask for Home once its app is up.
N=0
while [ -z "$(pidof KPPMainApp 2>/dev/null)" ] && [ "$N" -lt 90 ]; do sleep 1; N=$((N + 1)); done
N=0
while [ "$N" -lt 6 ]; do
    sleep 5
    lipc-set-prop com.lab126.appmgrd start app://com.lab126.booklet.home >/dev/null 2>&1 || true
    sleep 3
    [ "$(lipc-get-prop com.lab126.appmgrd activeApp 2>/dev/null)" = "com.lab126.KPPMainApp" ] && break
    N=$((N + 1))
done

if [ "$CLEAN" = "1" ]; then
    echo "Done."
    exit 0
fi
echo "Kindle UI restored, but Android did not stop cleanly. Reboot before starting it again."
exit 1
