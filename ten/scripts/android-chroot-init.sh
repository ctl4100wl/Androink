#!/system/bin/sh
# Android 10 chroot init for the Kindle Paperwhite 5. Stands in for Android's /init, which
# must never run here: it would take over SELinux, mounts, power and networking.
# Exit codes: 10 = back to the Kindle was asked for, anything else = Android stopped by itself.

# Only inside the Android image, never on the Kindle's own system
[ -f /system/etc/pw5-env.sh ] && [ -f /system/etc/pw5-build ] || exit 1
. /system/etc/pw5-env.sh        # PATH, BOOTCLASSPATH, ... written by build_image.sh
BOOT_LOG=/data/boot.log
SERVICES="media extractor audio codec"

log() {
    echo "[android-chroot] $1" >>"$BOOT_LOG"
    echo "[android-chroot] $1"
}

# dir MODE UID GID PATH
dir() {
    [ -d "$4" ] || mkdir -p "$4"
    chown "$2:$3" "$4"
    chmod "$1" "$4"
}

# protect PID...: the kernel must never kill these when memory runs out. Losing one ends Android, which
# is how 8.1 sometimes fell back to the Kindle. Apps are not protected: Android sets their value itself.
protect() {
    for q in "$@"; do echo -1000 > "/proc/$q/oom_score_adj" 2>/dev/null || log "WARNING: cannot protect $q"; done
}

umask 022
dir 0771 1000 1000 /data
: > "$BOOT_LOG"
log "Preparing isolated Android 10 environment..."

# Code compiled against a different framework build must not be reused.
if [ "$(cat /system/etc/pw5-build)" != "$(cat /data/.pw5-build 2>/dev/null)" ]; then
    rm -rf /data/dalvik-cache
    cat /system/etc/pw5-build > /data/.pw5-build
fi

# The shell keeps "<<" texts in a temporary file, and /data/local/tmp may not exist yet
export TMPDIR=/dev
# The same folders and owners as in Google's init.rc
while read -r m u g d; do [ -z "$d" ] || dir "$m" "$u" "$g" "$d"; done <<'D'
01771 1000 9998 /data/misc
0700 1017 1017 /data/misc/keystore
0700 1000 1000 /data/misc/gatekeeper
0771 1000 1000 /data/misc/keychain
0750 0 2000 /data/misc/net
0775 1000 1000 /data/misc/zoneinfo
0771 1000 1000 /data/misc/textclassifier
0771 1037 1037 /data/misc/shared_relro
0700 1000 1000 /data/misc/systemkeys
0770 1010 1010 /data/misc/wifi
0770 1000 1000 /data/misc/ethernet
0771 0 0 /data/misc/user
0771 1000 1000 /data/misc/user/0
0700 1013 1013 /data/misc/media
0700 1041 1041 /data/misc/audioserver
0771 1000 2000 /data/misc/boottrace
0700 1000 1000 /data/misc/reboot
0771 1000 1000 /data/misc/profiles
0771 1000 1000 /data/misc/profiles/cur
0771 1000 1000 /data/misc/profiles/cur/0
0771 1000 1000 /data/misc/profiles/ref
0770 1000 2000 /data/misc/profman
0755 0 0 /data/misc/pw5-gpu
0755 1000 1000 /data/misc/installd
0774 1000 1000 /data/misc/network_watchlist
0770 1000 1000 /data/misc/stats-service
0771 1000 1000 /data/misc/gcov
0771 0 0 /data/vendor
0771 0 0 /data/vendor_ce
0771 0 0 /data/vendor_de
0750 1000 1000 /data/apex
0750 1000 1000 /data/app-staging
0700 1000 1000 /data/rollback
0771 1000 1000 /data/server_configurable_flags
0775 1000 1000 /data/preloads
0751 0 0 /data/local
0771 2000 2000 /data/local/tmp
0771 1000 1000 /data/data
0771 1000 1000 /data/app
0771 1000 1000 /data/app-private
0771 1000 1000 /data/app-ephemeral
0700 0 0 /data/app-asec
0771 1000 1000 /data/app-lib
0700 0 0 /data/property
0771 1000 1000 /data/tombstones
0771 0 0 /data/dalvik-cache
0711 0 0 /data/dalvik-cache/arm
0771 1000 1000 /data/resource-cache
0770 1019 1019 /data/drm
0770 1031 1031 /data/mediadrm
0775 1000 1000 /data/anr
0700 1000 1000 /data/backup
0700 1000 1000 /data/ss
0775 1000 1000 /data/system
0700 1000 1000 /data/system/heapdump
0775 1000 1000 /data/system/users
0700 1000 1000 /data/system/users/0
0770 1000 1000 /data/system_de
0770 1000 1000 /data/system_de/0
0770 1000 1000 /data/system_ce
0770 1000 1000 /data/system_ce/0
01771 1000 9998 /data/misc_de
01771 1000 9998 /data/misc_de/0
01771 1000 9998 /data/misc_ce
01771 1000 9998 /data/misc_ce/0
0711 1000 1000 /data/user
0711 1000 1000 /data/user_de
0771 1000 1000 /data/user_de/0
0770 1023 1023 /data/media
0770 1023 1023 /data/media/0
0770 1023 1023 /data/media/obb
0770 1000 2001 /data/cache
0700 1000 1000 /data/cache/backup_stage
0700 1000 1000 /data/cache/backup
0700 0 0 /mnt/secure
0755 0 1000 /mnt/asec
0755 0 1000 /mnt/obb
0750 0 1023 /mnt/media_rw
0755 0 0 /mnt/user
0755 0 0 /mnt/user/0
0771 1000 1000 /mnt/expand
0711 0 0 /mnt/appfuse
0755 0 0 /mnt/runtime
0755 0 0 /mnt/runtime/default
0755 0 0 /mnt/runtime/default/self
0755 0 0 /mnt/runtime/default/emulated
0755 0 0 /mnt/runtime/read
0755 0 0 /mnt/runtime/read/self
0755 0 0 /mnt/runtime/read/emulated
0755 0 0 /mnt/runtime/write
0755 0 0 /mnt/runtime/write/self
0755 0 0 /mnt/runtime/write/emulated
0755 0 0 /mnt/runtime/full
0755 0 0 /mnt/runtime/full/self
0755 0 0 /mnt/runtime/full/emulated
0755 0 0 /mnt/product
0755 0 0 /storage
D
unset TMPDIR
[ -d /data/misc/keystore ] || log "WARNING: could not create the data folders"
[ -h /data/user/0 ] || ln -s /data/data /data/user/0
[ -h /mnt/user/0/primary ] || ln -s /storage/emulated/0 /mnt/user/0/primary
echo 3 > /data/.layout_version
rm -f /data/.pw5-powerctl /data/data/com.pw5.exit/files/exit
rm -f /dev/socket/*

for dev in /dev/binder /dev/hwbinder /dev/ashmem /dev/fuse /dev/graphics/fb0; do
    if [ -c "$dev" ]; then log "$dev OK"; else log "WARNING: $dev missing"; fi
done

# 1. System properties, before anything that reads them
/sbin/pw5-prop-init >>"$BOOT_LOG" 2>&1 &
PROP_PID=$!
I=0
while [ ! -S /dev/socket/property_service ] && [ "$I" -lt 100 ]; do sleep 0.1; I=$((I + 1)); done
TZONE="$(cat /data/.timezone 2>/dev/null)"
[ -z "$TZONE" ] || setprop persist.sys.timezone "$TZONE"
log "properties: Android $(getprop ro.build.version.release) on $(getprop ro.product.model)"

wait_socket() {
    I=0
    while [ ! -S "$1" ] && [ "$I" -lt 50 ]; do sleep 0.1; I=$((I + 1)); done
    [ -S "$1" ] || log "WARNING: $1 did not appear"
}

# 2. Logs (at most 3 x 1 MB)
/system/bin/logd >>"$BOOT_LOG" 2>&1 &
LOGD_PID=$!
for s in logd logdr logdw; do
    wait_socket "/dev/socket/$s"
    chmod 0666 "/dev/socket/$s"
done
rm -f /data/logcat.txt*
/system/bin/logcat -v time -f /data/logcat.txt -r 1024 -n 2 >/dev/null 2>&1 &

# 3. Service managers: binder and hwbinder nodes are private to this chroot
# As root, like in 5.1: until a reboot the kernel accepts only the user that first managed this binder
/sbin/pw5-run 0 0 3009 /system/bin/servicemanager >>"$BOOT_LOG" 2>&1 &
SM_PID=$!
/sbin/pw5-run 1000 1000 3009 /system/bin/hwservicemanager >>"$BOOT_LOG" 2>&1 &
HWSM_PID=$!
I=0
while [ "$(getprop hwservicemanager.ready)" != "true" ] && [ "$I" -lt 50 ]; do sleep 0.1; I=$((I + 1)); done
[ "$(getprop hwservicemanager.ready)" = "true" ] || log "WARNING: hwservicemanager is not ready"

# 4. vold, netd and apexd are answered inside system_server (Pw5Stubs.java). Only name lookups need help.
/sbin/pw5-daemon-stub /dev/socket/mdns >>"$BOOT_LOG" 2>&1 &
/sbin/pw5-dnsproxy /dev/socket/dnsproxyd >>"$BOOT_LOG" 2>&1 &

# Shared storage: /data/media seen with Android's permissions
/system/bin/pw5-sdcard -u 1023 -g 1023 -m -w /data/media emulated >>"$BOOT_LOG" 2>&1 &
I=0
while ! grep -q ' /mnt/runtime/write/emulated ' /proc/mounts && [ "$I" -lt 50 ]; do sleep 0.1; I=$((I + 1)); done
grep -q ' /mnt/runtime/write/emulated ' /proc/mounts || log "WARNING: shared storage is not mounted"
mount -o bind /mnt/runtime/write/emulated /mnt/runtime/full/emulated

# 5. Memory policy: keeps apps in zram, stops cached ones when RAM and zram run out
/sbin/pw5-sock-exec lmkd /dev/socket/lmkd 0660 /system/bin/lmkd >>"$BOOT_LOG" 2>&1 &
LMKD_PID=$!
wait_socket /dev/socket/lmkd
chown 1000:1000 /dev/socket/lmkd

# 6. Screen
/sbin/pw5-run 1000 1003 1026,3009 /system/bin/surfaceflinger >>"$BOOT_LOG" 2>&1 &
SF_PID=$!
protect "$PROP_PID" "$LOGD_PID" "$SM_PID" "$HWSM_PID" "$LMKD_PID" "$SF_PID" $$

# The boot animation ends by itself when the home screen is ready. ANDROID_BOOTANIM=0 leaves it out.
[ -z "${ANDROID_BOOTANIM_FPS:-}" ] || [ "$ANDROID_BOOTANIM_FPS" = 0 ] || setprop ro.pw5.bootanim.fps "$ANDROID_BOOTANIM_FPS"
[ "${ANDROID_BOOTANIM:-1}" = "1" ] && /sbin/pw5-run 1003 1003 - /system/bin/pw5-bootanim >>"$BOOT_LOG" 2>&1 &

# 7. Everything else runs as its own user, as in Google's .rc files
start_service() {
    n="$1"
    case "$n" in
        media)     set -- 1013 1005 1006,1026,1031,3003,3007 /system/bin/mediaserver ;;
        extractor) set -- 1040 1040 1026,1031 /system/bin/mediaextractor ;;
        audio)     set -- 1041 1005 1006,1013,1026,1031,3003,3007 /system/bin/audioserver ;;
        codec)     set -- 1046 1006 1026,1031 "/vendor/bin/hw/android.hardware.media.omx@1.0-service" ;;
    esac
    /sbin/pw5-run "$@" >>"$BOOT_LOG" 2>&1 &
    eval "PID_$n=$!"
}
/sbin/pw5-run 1017 1017 1026,3009 /system/bin/keystore /data/misc/keystore >>"$BOOT_LOG" 2>&1 &
/sbin/pw5-run 1000 1000 - /system/bin/gatekeeperd /data/misc/gatekeeper >>"$BOOT_LOG" 2>&1 &
/sbin/pw5-run 1000 1000 - /system/bin/idmap2d >>"$BOOT_LOG" 2>&1 &
/sbin/pw5-run 1000 1000 - "/system/bin/hw/android.hidl.allocator@1.0-service" >>"$BOOT_LOG" 2>&1 &
for s in $SERVICES; do start_service "$s"; done

# adbd is opt-in: it is a shell on TCP port 5555
if [ "${ANDROID_ADB:-0}" = "1" ] && [ -x /sbin/adbd ]; then
    log "Starting adbd on TCP port 5555"
    setprop service.adb.tcp.port 5555
    /sbin/adbd >>"$BOOT_LOG" 2>&1 &
fi

start_zygote() {
    [ -z "${INSTALLD_PID:-}" ] || kill -9 "$INSTALLD_PID" 2>/dev/null
    /system/bin/installd >>"$BOOT_LOG" 2>&1 &
    INSTALLD_PID=$!
    # Zygote refuses to fork while a file it does not know (such as our log) is open
    /sbin/pw5-sock-exec zygote /dev/socket/zygote 0660 \
        /sbin/pw5-sock-exec usap_pool_primary /dev/socket/usap_pool_primary 0660 \
        /sbin/pw5-unshare /system/bin/app_process32 -Xzygote /system/bin --zygote --start-system-server </dev/null >/dev/null 2>&1 &
    ZYGOTE_PID=$!
    sleep 0.2
    wait_socket /dev/socket/zygote
    wait_socket /dev/socket/usap_pool_primary
    chown 0:1000 /dev/socket/zygote /dev/socket/usap_pool_primary
    protect "$ZYGOTE_PID" "$INSTALLD_PID"
}
start_zygote
log "Started (sm=$SM_PID hwsm=$HWSM_PID sf=$SF_PID zygote=$ZYGOTE_PID). Log: /data/logcat.txt"

if [ "${ANDROID_NONINTERACTIVE:-0}" != "1" ] && [ -t 0 ]; then
    log "Interactive shell (type 'exit', then run stop_android.sh)."
    exec /system/bin/sh
fi

# APKs queued by start_android.sh. Failures are tried again on the next start.
install_queued() {
    for a in /data/apk-queue/*.apk; do
        [ -f "$a" ] || continue
        id="$(cat "${a%.apk}.id")"
        chmod 0644 "$a"
        out="$(/system/bin/pm install -r "$a" 2>&1)"
        case "$out" in
            *Success*) echo "$id" >> /data/.apks-done; log "Installed: $id" ;;
            *) log "Install FAILED: $id: $out" ;;
        esac
        rm -f "$a" "${a%.apk}.id"
    done
}

RESTARTS=0
BOOTED=0
while :; do
    sleep 2
    if [ "$BOOTED" = "0" ] && [ "$(getprop sys.boot_completed)" = "1" ]; then
        BOOTED=1
        log "BOOT COMPLETED"
        # Once: no animations, each frame costs the panel 0.1 s or more. Settings can turn them on again.
        if [ ! -f /data/.pw5-noanim ] && ! grep -q pw5anim /proc/cmdline; then
            for s in window_animation_scale transition_animation_scale animator_duration_scale; do
                settings put global $s 0
            done
            : > /data/.pw5-noanim
        fi
        # Once: stay on until the power button is pressed, and show the lock screen then. Images up to
        # 0.3.1 fell asleep after 30 minutes and nothing could wake them; a kept /data still has that setting.
        if [ ! -f /data/.pw5-sleepfix ]; then
            [ "$(settings get system screen_off_timeout)" != 1800000 ] || settings put system screen_off_timeout 2147483647
            locksettings set-disabled false >/dev/null 2>&1
            : > /data/.pw5-sleepfix
        fi
        # The test window on the PC (ui/window.sh) shows all animations
        if grep -q pw5anim /proc/cmdline; then
            for s in window_animation_scale transition_animation_scale animator_duration_scale; do
                settings put global $s 1
            done
        fi
        install_queued &
    fi
    # "Exit to Kindle", or Power off / Restart in Android's own power menu
    if [ -f /data/data/com.pw5.exit/files/exit ] || [ -f /data/.pw5-powerctl ]; then
        rm -f /data/data/com.pw5.exit/files/exit /data/.pw5-powerctl
        log "Exit to Kindle requested"
        exit 10
    fi
    for p in "$PROP_PID" "$SM_PID" "$HWSM_PID" "$SF_PID"; do
        kill -0 "$p" 2>/dev/null && continue
        log "FATAL: a core service exited (prop=$PROP_PID sm=$SM_PID hwsm=$HWSM_PID sf=$SF_PID, gone: $p)"
        exit 1
    done
    if ! kill -0 "$ZYGOTE_PID" 2>/dev/null; then
        RESTARTS=$((RESTARTS + 1))
        if [ "$RESTARTS" -gt 2 ]; then
            log "FATAL: Android keeps crashing, see /data/logcat.txt"
            exit 1
        fi
        log "zygote/system_server exited, restart $RESTARTS/2"
        BOOTED=0
        setprop sys.boot_completed 0
        start_zygote
    fi
    for s in $SERVICES; do
        eval "p=\$PID_$s; r=\${FAILS_$s:-0}"
        kill -0 "$p" 2>/dev/null && continue
        [ "$r" -lt 10 ] || continue
        eval "FAILS_$s=$((r + 1))"
        log "$s exited, restarting"
        start_service "$s"
    done
done
