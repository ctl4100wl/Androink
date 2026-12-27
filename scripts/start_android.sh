#!/bin/sh
# Start AOSP 5.1 (API 22) chroot on Kindle Paperwhite 5 (bellatrix, 4.9.77-lab126).
# Kills Kindle's Java/UI framework to reclaim ~360-400MB+ RAM, enables 1GB swap,
# loads ashmem_linux.ko + vfb_pw5.ko (and binder_linux.ko only if /dev/binder is absent),
# mounts the stripped 4.9-compatible ext3 image, draws E-Ink boot progress via
# eips, starts pw5-eink-bridge, and enters the chroot.

set -u

# Prefer /mnt/base-us/android for loop-mounted image, but keep exec path on /mnt/us/android
# because /mnt/base-us is mounted with noexec on PW5.
EXEC_DIR="/mnt/us/android"
if [ -z "${ANDROID_DIR:-}" ]; then
    if [ -d /mnt/base-us/android ]; then
        ANDROID_DIR="/mnt/base-us/android"
    else
        ANDROID_DIR="/mnt/us/android"
    fi
fi

IMG="${ANDROID_IMG:-$ANDROID_DIR/android51-pw5.ext3}"
if [ ! -f "$IMG" ] && [ -f "$ANDROID_DIR/android51-pw5.ext4" ]; then
    IMG="$ANDROID_DIR/android51-pw5.ext4"
fi
SWAPFILE="${ANDROID_SWAP:-$ANDROID_DIR/swapfile}"
SWAP_MB="${SWAP_MB:-1024}"
MNT="/tmp/android"
BRIDGE_BIN="$EXEC_DIR/pw5-eink-bridge"
BRIDGE_PID_FILE="/tmp/pw5-eink-bridge.pid"
STOP_FLAG="/tmp/pw5-android-stopping"
UI_STOPPED=0

# /tmp is a symlink to /var/tmp on the PW5, so /proc/<pid>/root shows the real path.
android_pids() {
    real="$(readlink -f "$MNT" 2>/dev/null)"
    [ -n "$real" ] || return 0
    for p in /proc/[0-9]*; do
        if [ "$(readlink "$p/root" 2>/dev/null)" = "$real" ]; then
            echo "${p#/proc/}"
        fi
    done
}

# "losetup -a" prints nothing on the PW5; sysfs always knows what is attached.
image_loops() {
    for b in /sys/block/loop*/loop/backing_file; do
        [ -f "$b" ] || continue
        case "$(cat "$b" 2>/dev/null)" in
            */android51-pw5.ext[34]*) b="${b#/sys/block/loop}"; echo "${b%%/*}" ;;
        esac
    done
}

mem_summary() {
    awk '
        /^MemTotal:/     { t=$2 }
        /^MemAvailable:/ { a=$2 }
        /^MemFree:/      { f=$2 }
        /^SwapTotal:/    { st=$2 }
        /^SwapFree:/     { sf=$2 }
        END {
            avail = (a > 0) ? int(a/1024) : int(f/1024)
            printf "%dMB free/%dMB | Swap:%dMB", avail, int(t/1024), int(st/1024)
        }
    ' /proc/meminfo 2>/dev/null || echo "n/a"
}

EIPS_ROW=2
ui_clear() {
    if command -v eips >/dev/null 2>&1; then
        eips -c >/dev/null 2>&1 || true
        eips 2 0 "=== Kindle PW5 Android 5.1 PoC ===" >/dev/null 2>&1 || true
        EIPS_ROW=2
    fi
    return 0
}

ui_log() {
    echo "$1"
    if command -v eips >/dev/null 2>&1; then
        eips 2 "$EIPS_ROW" "$1" >/dev/null 2>&1 || true
        EIPS_ROW=$((EIPS_ROW + 1))
        if [ "$EIPS_ROW" -gt 38 ]; then
            EIPS_ROW=2
        fi
    fi
    return 0
}

fail_msg() {
    ui_log "ERROR: $1"
    dmesg | tail -n 10 | while read -r line; do
        echo "dmesg: $line"
    done
    if command -v eips >/dev/null 2>&1; then
        eips 2 "$EIPS_ROW" "See /mnt/us/android/start.log for details" >/dev/null 2>&1 || true
    fi
    # Never leave the Kindle without a UI.
    if [ "$UI_STOPPED" = "1" ] && [ -x "$EXEC_DIR/stop_android.sh" ]; then
        sleep 5
        "$EXEC_DIR/stop_android.sh"
    fi
    exit 1
}

if [ "$(id -u)" != "0" ]; then
    echo "ERROR: must run as root"
    exit 1
fi

echo "=== Kindle PW5 AOSP 5.1 Launcher ==="
echo "Kernel: $(uname -r)"
echo "Dir:    $ANDROID_DIR"
echo "Image:  $IMG"
echo "Memory BEFORE stopping Kindle framework: $(mem_summary)"

# 0. Check everything that can be checked BEFORE taking the Kindle UI down
if [ -n "$(android_pids)" ]; then
    fail_msg "Android is already running. Use Stop first."
fi
if ! mountpoint -q "$MNT" 2>/dev/null && [ -n "$(image_loops)" ]; then
    fail_msg "Image is still attached to a loop device. Use Stop first."
fi
for f in "$IMG" "$ANDROID_DIR/ashmem_linux.ko" "$ANDROID_DIR/vfb_pw5.ko" "$BRIDGE_BIN"; do
    [ -f "$f" ] || fail_msg "missing $f"
done
# The image lives on the partition a PC gets in USB drive mode. Both writing to it at once
# destroys the partition, so never start while a PC has it...
DRIVE="$(lipc-get-prop com.lab126.volumd driveModeState 2>/dev/null)"
case "${DRIVE:-0}" in
    0) ;;
    *) fail_msg "USB drive mode is on. Eject and unplug the Kindle first." ;;
esac
rm -f "$STOP_FLAG"

# ...and pause volumd, which switches drive mode on, until the image is unmounted
# (KOReader does the same). stop_android.sh resumes it. Its lipc properties hang meanwhile.
freeze_volumd() {
    VPIDS="$(pidof volumd 2>/dev/null)"
    [ -n "$VPIDS" ] || return 1
    kill -STOP $VPIDS 2>/dev/null || return 1
    sleep 1
    for p in $VPIDS; do
        grep -q '^State:[[:space:]]*T' "/proc/$p/status" 2>/dev/null || return 1
    done
    grep -q ' /mnt/base-us ' /proc/mounts
}
if ! freeze_volumd; then
    kill -CONT $(pidof volumd 2>/dev/null) 2>/dev/null
    fail_msg "Could not block USB drive mode, so Android was not started."
fi

# 1. Stop Kindle UI / reader services. Do NOT add cmd (connection manager), wifid, phd,
# sshd or usbnet jobs here: networking must stay exactly as it is.
SERVICES="lab126_gui framework x webreader pillow kb kfxreader"
UI_STOPPED=1
echo "Stopping Kindle GUI/framework services..."
for svc in $SERVICES; do
    if command -v stop >/dev/null 2>&1; then
        stop "$svc" >/dev/null 2>&1 || true
    fi
done

# Keep powerd from showing the screensaver or suspending while Android runs.
lipc-set-prop com.lab126.powerd preventScreenSaver 1 >/dev/null 2>&1 || \
    echo "WARNING: could not set preventScreenSaver"

sleep 2
sync
echo 3 > /proc/sys/vm/drop_caches 2>/dev/null || true

ui_clear
ui_log "[1/6] Kindle UI stopped (kernel $(uname -r))"

# 2. Ensure >=512MB swap is active (PW5 5.18.x already provides 1GB /dev/zram0!)
SWAP_KB="$(awk '/^SwapTotal:/{print $2}' /proc/meminfo 2>/dev/null || echo 0)"
if [ "${SWAP_KB:-0}" -lt 524288 ]; then
    if ! grep -q "swapfile" /proc/swaps 2>/dev/null; then
        if [ ! -f "$SWAPFILE" ]; then
            ui_log "[2/6] Creating ${SWAP_MB}MB swapfile (takes ~1 min)..."
            if ! dd if=/dev/zero of="$SWAPFILE" bs=1M count="$SWAP_MB"; then
                ui_log "WARNING: dd swapfile failed, continuing without swap"
            else
                chmod 0600 "$SWAPFILE" 2>/dev/null || true
                mkswap "$SWAPFILE" >/dev/null 2>&1 || ui_log "WARNING: mkswap failed"
            fi
        fi
        if [ -f "$SWAPFILE" ]; then
            if swapon "$SWAPFILE" 2>/dev/null; then
                sysctl -w vm.swappiness=60 >/dev/null 2>&1 || true
            elif command -v losetup >/dev/null 2>&1; then
                SWAP_LOOP="$(losetup -f 2>/dev/null || true)"
                if [ -n "$SWAP_LOOP" ] && losetup "$SWAP_LOOP" "$SWAPFILE" 2>/dev/null; then
                    if swapon "$SWAP_LOOP" 2>/dev/null; then
                        sysctl -w vm.swappiness=60 >/dev/null 2>&1 || true
                        ui_log "[2/6] Swap enabled via loop $SWAP_LOOP"
                    else
                        losetup -d "$SWAP_LOOP" 2>/dev/null || true
                        ui_log "WARNING: swapon failed even via loop; continuing"
                    fi
                else
                    ui_log "WARNING: could not attach swap loop; continuing"
                fi
            else
                ui_log "WARNING: swapon $SWAPFILE failed; continuing without swap"
            fi
        fi
    fi
fi
ui_log "[2/6] RAM: $(mem_summary)"

# 3. Load ashmem_linux.ko (required: CONFIG_ASHMEM is disabled in bellatrix defconfig)
if [ ! -c /dev/ashmem ]; then
    if [ -f "$ANDROID_DIR/ashmem_linux.ko" ]; then
        ui_log "[3/6] Loading ashmem_linux.ko..."
        if ! insmod "$ANDROID_DIR/ashmem_linux.ko"; then
            fail_msg "insmod ashmem_linux.ko failed (check dmesg)"
        fi
        sleep 1
    else
        fail_msg "$ANDROID_DIR/ashmem_linux.ko missing"
    fi
else
    ui_log "[3/6] /dev/ashmem already present"
fi
[ -c /dev/ashmem ] && chmod 0666 /dev/ashmem 2>/dev/null || true

# 4. Check Binder (built into mt8110-bellatrix_defconfig via CONFIG_ANDROID_BINDER_IPC=y)
if [ ! -c /dev/binder ]; then
    if grep -q ' binder$' /proc/misc 2>/dev/null; then
        MINOR=$(awk '/ binder$/{print $1}' /proc/misc)
        mknod /dev/binder c 10 "$MINOR"
        ui_log "[4/6] Created /dev/binder (minor $MINOR)"
    elif [ -f "$ANDROID_DIR/binder_linux.ko" ]; then
        ui_log "[4/6] Loading binder_linux.ko..."
        if ! insmod "$ANDROID_DIR/binder_linux.ko"; then
            fail_msg "insmod binder_linux.ko failed"
        fi
        sleep 1
    else
        ui_log "[4/6] WARNING: /dev/binder missing"
    fi
else
    ui_log "[4/6] /dev/binder OK"
fi
[ -c /dev/binder ] && chmod 0666 /dev/binder 2>/dev/null || true

# 4b. Load virtual RGBA8888 framebuffer (vfb_pw5.ko -> /dev/fb1) for SurfaceFlinger
FB_W=1236
FB_H=1648
if [ -x "$BRIDGE_BIN" ]; then
    RES="$("$BRIDGE_BIN" --fb /dev/fb0 --print-res 2>/dev/null || true)"
    if [ -n "$RES" ]; then
        FB_W="$(echo "$RES" | awk '{print $1}')"
        FB_H="$(echo "$RES" | awk '{print $2}')"
    fi
fi
if [ ! -c /dev/fb1 ] && [ -f "$ANDROID_DIR/vfb_pw5.ko" ]; then
    ui_log "[4/6] Loading vfb_pw5.ko (${FB_W}x${FB_H} 32bpp)..."
    if ! insmod "$ANDROID_DIR/vfb_pw5.ko" xres="$FB_W" yres="$FB_H" bpp=32; then
        ui_log "WARNING: insmod vfb_pw5.ko failed (check dmesg)"
    fi
    sleep 1
fi
[ -c /dev/fb1 ] && chmod 0666 /dev/fb1 2>/dev/null || true

# 5. Mount stripped AOSP 5.1 ext3 image (handle Kindle 5.14+ /dev/loop/X layout)
if [ ! -f "$IMG" ]; then
    fail_msg "image not found at $IMG"
fi
mkdir -p "$MNT"

if ! mountpoint -q "$MNT" 2>/dev/null; then
    ui_log "[5/6] Mounting $(basename "$IMG")..."
    FSTYPE="ext3"
    case "$IMG" in
        *.ext4) FSTYPE="ext4" ;;
    esac
    # Replays the journal and repairs damage left by a hard reset. 0/1 = OK.
    if command -v e2fsck >/dev/null 2>&1; then
        e2fsck -p "$IMG"
        FSCK_RC=$?
        if [ "$FSCK_RC" -ge 4 ]; then
            fail_msg "e2fsck found damage it cannot fix by itself (rc=$FSCK_RC)"
        fi
    fi
    MOUNTED_OK=0
    if command -v losetup >/dev/null 2>&1; then
        LOOPDEV=$(losetup -f 2>/dev/null || true)
        # losetup -f answers /dev/loopN, but the PW5 names its nodes /dev/loop/N
        if [ -n "$LOOPDEV" ] && [ ! -b "$LOOPDEV" ] && [ -b "/dev/loop/${LOOPDEV#/dev/loop}" ]; then
            LOOPDEV="/dev/loop/${LOOPDEV#/dev/loop}"
        fi
        if [ -n "$LOOPDEV" ]; then
            if losetup "$LOOPDEV" "$IMG" 2>/dev/null; then
                if mount -t "$FSTYPE" -o rw,noatime "$LOOPDEV" "$MNT" 2>/dev/null || \
                   mount -t ext4 -o rw,noatime "$LOOPDEV" "$MNT"; then
                    MOUNTED_OK=1
                else
                    losetup -d "$LOOPDEV" 2>/dev/null || true
                fi
            fi
        fi
    fi
    if [ "$MOUNTED_OK" -eq 0 ]; then
        if mount -t "$FSTYPE" -o loop,rw,noatime "$IMG" "$MNT" 2>/dev/null || \
           mount -t ext4 -o loop,rw,noatime "$IMG" "$MNT"; then
            MOUNTED_OK=1
        fi
    fi
    if [ "$MOUNTED_OK" -eq 0 ]; then
        fail_msg "mount failed for $IMG"
    fi
else
    ui_log "[5/6] $MNT already mounted"
fi

# 6. Mount virtual filesystems with an ISOLATED tmpfs /dev so Android gets its own
# built-in /dev/vndbinder (c 10 56) as /dev/binder without colliding with Kindle's
# ipcservicemanager on host /dev/binder (c 10 58), and /dev/graphics/fb0 -> vfb_pw5 (c 29 1).
for d in proc sys dev; do
    mkdir -p "$MNT/$d"
done
mountpoint -q "$MNT/proc" 2>/dev/null || mount -t proc proc "$MNT/proc" || fail_msg "mount proc failed"
mountpoint -q "$MNT/sys"  2>/dev/null || mount -t sysfs -o ro sysfs "$MNT/sys" || fail_msg "mount sysfs failed"
mountpoint -q "$MNT/dev"  2>/dev/null || mount -t tmpfs -o mode=0755 tmpfs "$MNT/dev" || fail_msg "mount tmpfs /dev failed"

# Android must not reach the kernel's reboot/crash trigger or change hardware state:
# /sys above is mounted read-only, and sysrq-trigger is covered by /dev/null.
if [ -e "$MNT/proc/sysrq-trigger" ] && ! grep -q "$(readlink -f "$MNT")/proc/sysrq-trigger " /proc/mounts; then
    mount -o bind /dev/null "$MNT/proc/sysrq-trigger" 2>/dev/null || echo "WARNING: sysrq-trigger not covered"
fi

for sub in pts shm socket graphics input; do
    mkdir -p "$MNT/dev/$sub"
done
mountpoint -q "$MNT/dev/pts" 2>/dev/null || mount -t devpts devpts "$MNT/dev/pts" 2>/dev/null || mount -o bind /dev/pts "$MNT/dev/pts" || true
mountpoint -q "$MNT/dev/shm" 2>/dev/null || mount -t tmpfs tmpfs "$MNT/dev/shm" || true
chmod 1777 "$MNT/dev/socket" "$MNT/dev/shm" 2>/dev/null || true

# Copy essential standard char devices into isolated /dev
for node in null zero full random urandom tty ptmx kmsg; do
    if [ -c "/dev/$node" ] && [ ! -c "$MNT/dev/$node" ]; then
        DEVNUM=$(stat -c '%t %T' "/dev/$node" 2>/dev/null || true)
        if [ -n "$DEVNUM" ]; then
            MAJ=$(printf '%d' "0x$(echo "$DEVNUM" | awk '{print $1}')")
            MIN=$(printf '%d' "0x$(echo "$DEVNUM" | awk '{print $2}')")
            mknod "$MNT/dev/$node" c "$MAJ" "$MIN" 2>/dev/null || true
            chmod 0666 "$MNT/dev/$node" 2>/dev/null || true
        fi
    fi
done
# Fallback static majors if stat wasn't available
[ -c "$MNT/dev/null" ]    || mknod -m 0666 "$MNT/dev/null"    c 1 3
[ -c "$MNT/dev/zero" ]    || mknod -m 0666 "$MNT/dev/zero"    c 1 5
[ -c "$MNT/dev/random" ]  || mknod -m 0666 "$MNT/dev/random"  c 1 8
[ -c "$MNT/dev/urandom" ] || mknod -m 0666 "$MNT/dev/urandom" c 1 9
[ -c "$MNT/dev/tty" ]     || mknod -m 0666 "$MNT/dev/tty"     c 5 0
[ -c "$MNT/dev/ptmx" ]    || mknod -m 0666 "$MNT/dev/ptmx"    c 5 2

# Silent audio sink: lets mediaserver publish AudioFlinger without sound hardware
[ -c "$MNT/dev/eac" ] || mknod -m 0666 "$MNT/dev/eac" c 1 3

# Ashmem device node
if [ -c /dev/ashmem ]; then
    AMIN="$(awk '/ ashmem$/{print $1}' /proc/misc 2>/dev/null || echo 34)"
    rm -f "$MNT/dev/ashmem"
    mknod -m 0666 "$MNT/dev/ashmem" c 10 "$AMIN"
    echo "Wired $MNT/dev/ashmem -> c 10 $AMIN"
fi

# Isolated Binder device node: prefer built-in vndbinder (or hwbinder) so we don't
# collide with Kindle's ipcservicemanager holding /dev/binder (c 10 58)!
rm -f "$MNT/dev/binder"
if grep -q ' vndbinder$' /proc/misc 2>/dev/null; then
    BMIN="$(awk '/ vndbinder$/{print $1}' /proc/misc)"
    mknod -m 0666 "$MNT/dev/binder" c 10 "$BMIN"
    ui_log "[4/6] Isolated Android /dev/binder -> vndbinder (c 10 $BMIN)"
elif grep -q ' hwbinder$' /proc/misc 2>/dev/null; then
    BMIN="$(awk '/ hwbinder$/{print $1}' /proc/misc)"
    mknod -m 0666 "$MNT/dev/binder" c 10 "$BMIN"
    ui_log "[4/6] Isolated Android /dev/binder -> hwbinder (c 10 $BMIN)"
elif [ -c /dev/binder ]; then
    BMIN="$(awk '/ binder$/{print $1}' /proc/misc 2>/dev/null || echo 58)"
    mknod -m 0666 "$MNT/dev/binder" c 10 "$BMIN"
    ui_log "[4/6] Mapped Android /dev/binder -> c 10 $BMIN"
fi

# Touch input devices (copy event* nodes for touchscreen)
for ev in /dev/input/event*; do
    [ -c "$ev" ] || continue
    base="$(basename "$ev")"
    # The power button stays with the Kindle; two owners would fight over sleep.
    case "$(cat "/sys/class/input/$base/device/name" 2>/dev/null)" in
        *pwrkey*) continue ;;
    esac
    if [ ! -c "$MNT/dev/input/$base" ]; then
        DEVNUM=$(stat -c '%t %T' "$ev" 2>/dev/null || true)
        if [ -n "$DEVNUM" ]; then
            MAJ=$(printf '%d' "0x$(echo "$DEVNUM" | awk '{print $1}')")
            MIN=$(printf '%d' "0x$(echo "$DEVNUM" | awk '{print $2}')")
            mknod -m 0666 "$MNT/dev/input/$base" c "$MAJ" "$MIN" 2>/dev/null || true
        fi
    fi
done

# Wire Android's /dev/graphics/fb0 to virtual RGBA8888 /dev/fb1 (major 29, minor 1)
rm -f "$MNT/dev/graphics/fb0"
if [ -c /dev/fb1 ]; then
    mknod -m 0666 "$MNT/dev/graphics/fb0" c 29 1
    echo "Wired $MNT/dev/graphics/fb0 -> /dev/fb1 (c 29 1)"
fi

# Android's /etc is a link to /system/etc (init normally makes it; media codecs need it).
# Never write through $MNT/etc from out here: the link would lead to the Kindle's own files.
if [ ! -L "$MNT/etc" ]; then
    rm -f "$MNT/etc/resolv.conf"
    rmdir "$MNT/etc" 2>/dev/null
    ln -s /system/etc "$MNT/etc"
fi
if [ -f /etc/resolv.conf ]; then
    cp /etc/resolv.conf "$MNT/system/etc/resolv.conf" 2>/dev/null || true
fi

# Android uses the Kindle's time zone, worked out from its current UTC offset
OFF="$(date +%z)"
case "$OFF" in
    +0000|-0000) TZONE="Etc/UTC" ;;
    [+-][01][0-9]00)
        H="${OFF#?}"; H="${H%00}"; H="${H#0}"
        # Etc names have the sign reversed
        case "$OFF" in +*) TZONE="Etc/GMT-$H" ;; *) TZONE="Etc/GMT+$H" ;; esac ;;
    +0330) TZONE="Asia/Tehran" ;;
    +0430) TZONE="Asia/Kabul" ;;
    +0530) TZONE="Asia/Kolkata" ;;
    +0545) TZONE="Asia/Kathmandu" ;;
    +0630) TZONE="Asia/Rangoon" ;;
    +0930) TZONE="Australia/Darwin" ;;
    -0330) TZONE="America/St_Johns" ;;
    *) TZONE="" ;;
esac
echo "$TZONE" > "$MNT/data/.timezone"
echo "Time zone: $OFF -> ${TZONE:-unknown}"

ui_log "Booting Android 5.1 (bootanimation + Launcher2)..."
ui_log "First boot takes a few minutes. Log: /tmp/android/data/boot.log"

# 6b. Queue APKs from the apks folder that are not installed yet; init installs them after boot
queue_apks() {
    Q="$MNT/data/apk-queue"
    rm -rf "$Q"
    mkdir -p "$Q"
    N=0
    for apk in "$EXEC_DIR/apks"/*.apk; do
        [ -f "$apk" ] || continue
        SIZE="$(stat -c %s "$apk")"
        ID="$(basename "$apk") $SIZE"
        grep -qxF "$ID" "$MNT/data/.apks-done" 2>/dev/null && continue
        # Room for the copy, the installed APK and its compiled code, plus 40 MB spare
        FREE_KB="$(df -k "$MNT" | awk 'END{print $(NF-2)}')"
        if [ "$FREE_KB" -lt $((SIZE / 1024 * 4 + 40960)) ]; then
            ui_log "Not enough space to install $(basename "$apk")"
            continue
        fi
        if cp "$apk" "$Q/$N.apk"; then
            echo "$ID" > "$Q/$N.id"
            N=$((N + 1))
        else
            rm -f "$Q/$N.apk"
        fi
    done
    [ "$N" -eq 0 ] || ui_log "$N new APK(s) will be installed after boot"
}
queue_apks

# 7. Start E-Ink display bridge in background
if [ -x "$BRIDGE_BIN" ]; then
    if [ -f "$BRIDGE_PID_FILE" ]; then
        kill "$(cat "$BRIDGE_PID_FILE")" 2>/dev/null || true
    fi
    if [ -c /dev/fb1 ]; then
        echo "[6/6] Starting pw5-eink-bridge (/dev/fb1 -> /dev/fb0)..."
        "$BRIDGE_BIN" --fb /dev/fb0 --mode convert --src /dev/fb1 --dither --interval 100 --waveform gl16 --full-every 20 --video --src-hz 15 \
            >/tmp/pw5-eink-bridge.log 2>&1 &
    else
        echo "[6/6] Starting pw5-eink-bridge (refresh fallback)..."
        "$BRIDGE_BIN" --fb /dev/fb0 --mode refresh --interval 120 --waveform gl16 --full-every 20 \
            >/tmp/pw5-eink-bridge.log 2>&1 &
    fi
    echo $! > "$BRIDGE_PID_FILE"
fi


# 8. Enter the Android chroot directly (no PID namespace: ART needs a matching /proc/self/maps).
ANDROID_NONINTERACTIVE="${ANDROID_NONINTERACTIVE:-0}"
echo "Entering AOSP 5.1 chroot (ANDROID_NONINTERACTIVE=$ANDROID_NONINTERACTIVE)..."
ANDROID_NONINTERACTIVE="$ANDROID_NONINTERACTIVE" ANDROID_ADB="${ANDROID_ADB:-0}" \
    chroot "$MNT" /sbin/android-chroot-init.sh
RC=$?

# 10 = the user tapped "Exit to Kindle" inside Android
if [ "$RC" = "10" ]; then
    echo "Exit requested from Android. Restoring Kindle UI."
    RESTORE_UI=1 "$EXEC_DIR/stop_android.sh"
    exit $?
fi

# Non-interactive init only returns when Android stopped. If the user did not ask for that,
# save the logs and give the Kindle UI back instead of leaving a frozen screen.
if [ "$ANDROID_NONINTERACTIVE" = "1" ] && [ ! -f "$STOP_FLAG" ]; then
    cp "$MNT/data/boot.log" "$MNT/data/logcat.txt" /mnt/us/android/ 2>/dev/null || true
    fail_msg "Android stopped (rc=$RC). Restoring Kindle UI."
fi
exit "$RC"
