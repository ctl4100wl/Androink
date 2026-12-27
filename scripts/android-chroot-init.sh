#!/system/bin/sh
# Minimal, 100% safe Android 5.1 chroot init for Kindle Paperwhite 5 (bellatrix).
# Uses pw5-prop-init (zero /init, zero SELinux, zero reboot()) to create
# /dev/__properties__ + /dev/socket/property_service directly in userspace.

export PATH=/sbin:/vendor/bin:/system/sbin:/system/bin:/system/xbin
export ANDROID_ROOT=/system
export ANDROID_DATA=/data
export ANDROID_ASSETS=/system/app
export ANDROID_STORAGE=/storage
export EXTERNAL_STORAGE=/storage/sdcard
export ASEC_MOUNTPOINT=/mnt/asec
export LOOP_MOUNTPOINT=/mnt/obb
export LD_LIBRARY_PATH=/vendor/lib:/system/lib
export BOOTCLASSPATH=/system/framework/core-libart.jar:/system/framework/conscrypt.jar:/system/framework/okhttp.jar:/system/framework/core-junit.jar:/system/framework/bouncycastle.jar:/system/framework/ext.jar:/system/framework/framework.jar:/system/framework/telephony-common.jar:/system/framework/voip-common.jar:/system/framework/ims-common.jar:/system/framework/mms-common.jar:/system/framework/android.policy.jar:/system/framework/apache-xml.jar
export SYSTEMSERVERCLASSPATH=/system/framework/services.jar:/system/framework/ethernet-service.jar:/system/framework/wifi-service.jar

BOOT_LOG=/data/boot.log

# Code compiled against a different framework build must not be reused.
if [ "$(cat /system/etc/pw5-build 2>/dev/null)" != "$(cat /data/.pw5-build 2>/dev/null)" ]; then
    rm -rf /data/dalvik-cache
    cat /system/etc/pw5-build > /data/.pw5-build
fi

mkdir -p /data/misc/wifi /data/misc/net /data/misc/media /data/drm /data/tombstones \
         /data/app-lib /data/app-asec /data/app-private /data/resource-cache /data/security
mkdir -p /data/data /data/app /data/app-private /data/dalvik-cache/arm \
         /data/system /data/misc/adb /data/misc/keystore /data/misc/user/0 \
         /data/local/tmp /data/property /data/media/0 /data/anr /cache/dalvik-cache \
         /dev/socket
# Must match storage_list.xml in framework-res, or MountService crashes system_server.
mkdir -p /storage/sdcard/Android/data /storage/sdcard/Android/obb /storage/sdcard/Android/media
chmod 0777 /storage/sdcard /storage/sdcard/Android /storage/sdcard/Android/*
[ -h /mnt/sdcard ] || { rmdir /mnt/sdcard; ln -s /storage/sdcard /mnt/sdcard; }
[ -h /sdcard ] || ln -s /storage/sdcard /sdcard
chmod 0771 /data /data/app /data/data /cache
chmod 0775 /data/system /data/app /data/app-private /data/anr /data/misc/user/0
chmod 1777 /data/local/tmp /dev/socket
chmod 0755 /data/dalvik-cache /data/dalvik-cache/arm
chown 1000:1000 /data/misc/wifi /data/app-lib /data/resource-cache /data/security 2>/dev/null || true
chmod 0700 /data/misc/keystore
chown 1000:1000 /data /data/system /data/app /data/app-private /data/data /data/anr /data/misc/user/0 2>/dev/null || true
echo 3 > /data/.layout_version

log() {
    echo "[android-chroot] $1" >>"$BOOT_LOG"
    echo "[android-chroot] $1"
}

: > "$BOOT_LOG"
log "Preparing isolated Android 5.1 environment (safe userspace init)..."

for dev in /dev/binder /dev/ashmem /dev/graphics/fb0; do
    if [ -c "$dev" ]; then
        chmod 0666 "$dev" 2>/dev/null || true
        log "$dev OK"
    else
        log "WARNING: $dev missing!"
    fi
done

# Clean stale sockets
rm -f /dev/socket/* 2>/dev/null || true

# 1. Start pw5-prop-init FIRST so /dev/__properties__ & property_service exist
if [ -x /sbin/pw5-prop-init ]; then
    log "Starting pw5-prop-init..."
    /sbin/pw5-prop-init >>"$BOOT_LOG" 2>&1 &
    PROP_PID=$!
    WAIT_I=0
    while [ ! -S /dev/socket/property_service ] && [ "$WAIT_I" -lt 30 ]; do
        sleep 1
        WAIT_I=$((WAIT_I + 1))
    done
    if [ -x /system/bin/getprop ]; then
        log "prop abilist32=$(/system/bin/getprop ro.product.cpu.abilist32) qemu=$(/system/bin/getprop ro.kernel.qemu) gles=$(/system/bin/getprop qemu.gles)"
    fi
    # Same time zone as the Kindle (written by start_android.sh)
    TZONE="$(cat /data/.timezone 2>/dev/null)"
    [ -z "$TZONE" ] || /system/bin/setprop persist.sys.timezone "$TZONE"
else
    log "ERROR: /sbin/pw5-prop-init missing!"
fi

# 2. Start logd (Android 5.1 logger daemon)
if [ -x /system/bin/logd ]; then
    log "Starting logd..."
    /system/bin/logd >>"$BOOT_LOG" 2>&1 &
    LOGD_PID=$!
    sleep 1
fi

# 3. Start servicemanager (isolated on /dev/vndbinder domain, patched libselinux.so)
log "Starting servicemanager..."
/system/bin/servicemanager >>"$BOOT_LOG" 2>&1 &
SM_PID=$!
sleep 1

# 4b. Start safe no-op netd & vold socket stubs (zero iptables/routing/mounts)
if [ -x /sbin/pw5-daemon-stub ]; then
    log "Starting safe no-op netd & vold socket stubs..."
    /sbin/pw5-daemon-stub /dev/socket/netd >>"$BOOT_LOG" 2>&1 &
    /sbin/pw5-daemon-stub /dev/socket/vold >>"$BOOT_LOG" 2>&1 &
    # Name lookups go to the Kindle's DNS servers
    mkdir -p /data/misc/ethernet
    chown 1000:1000 /data/misc/ethernet
    /sbin/pw5-dnsproxy /dev/socket/dnsproxyd /data/misc/ethernet/ipconfig.txt >>"$BOOT_LOG" 2>&1 &
    # NsdService blocks system_server forever until this one answers
    /sbin/pw5-daemon-stub /dev/socket/mdns >>"$BOOT_LOG" 2>&1 &
fi

# 4c. lmkd sets oom_score_adj; without it every app launch stalls for 3 seconds
/sbin/pw5-sock-exec lmkd /dev/socket/lmkd 0660 /system/bin/lmkd >>"$BOOT_LOG" 2>&1 &
chown 1000:1000 /dev/socket/lmkd 2>/dev/null || { sleep 1; chown 1000:1000 /dev/socket/lmkd; }

# 5. Start SurfaceFlinger (software libGLES_android.so -> /dev/graphics/fb0 = vfb_pw5 /dev/fb1)
if [ -x /system/bin/surfaceflinger ]; then
    log "Starting surfaceflinger..."
    /system/bin/surfaceflinger >>"$BOOT_LOG" 2>&1 &
    SF_PID=$!
    sleep 2
fi

# 6. Start bootanimation (renders onto SurfaceFlinger -> vfb_pw5 -> pw5-eink-bridge -> E-Ink)
if [ -x /system/bin/bootanimation ]; then
    log "Starting bootanimation..."
    /system/bin/bootanimation >>"$BOOT_LOG" 2>&1 &
    BA_PID=$!
fi

# 6b. Services system_server and apps wait for without a timeout
start_media() {
    /system/bin/mediaserver >>"$BOOT_LOG" 2>&1 &
    MEDIA_PID=$!
}
log "Starting keystore, drmserver, mediaserver..."
/system/bin/keystore /data/misc/keystore >>"$BOOT_LOG" 2>&1 &
/system/bin/drmserver >>"$BOOT_LOG" 2>&1 &
start_media

# 7. adbd is opt-in: it is a root shell on TCP 5555 with no authentication
if [ "${ANDROID_ADB:-0}" = "1" ] && [ -x /sbin/adbd ]; then
    log "Starting adbd (TCP port 5555, NO authentication)..."
    /sbin/adbd >>"$BOOT_LOG" 2>&1 &
fi

# 8. Capture logcat (rotated: at most 3 x 1 MB)
if [ -x /system/bin/logcat ]; then
    rm -f /data/logcat.txt*
    /system/bin/logcat -v time -f /data/logcat.txt -r 1024 -n 2 >/dev/null 2>&1 &
fi

# 9. Start zygote + system_server
APP_PROC=/system/bin/app_process32
[ -x "$APP_PROC" ] || APP_PROC=/system/bin/app_process
start_installd() {
    # installd dies with SIGPIPE when system_server crashes, so it restarts with zygote
    [ -n "${INSTALLD_PID:-}" ] && kill -9 "$INSTALLD_PID" 2>/dev/null
    rm -f /dev/socket/installd
    /sbin/pw5-sock-exec installd /dev/socket/installd 0666 /system/bin/installd >>"$BOOT_LOG" 2>&1 &
    INSTALLD_PID=$!
}
start_zygote() {
    start_installd
    /sbin/pw5-sock-exec zygote /dev/socket/zygote 0666 "$APP_PROC" -Xzygote /system/bin --zygote --start-system-server >>"$BOOT_LOG" 2>&1 &
    ZYGOTE_PID=$!
}
log "Starting zygote + system_server via $APP_PROC..."
start_zygote
log "Core services launched (prop=${PROP_PID:-none}, logd=${LOGD_PID:-none}, sm=$SM_PID, sf=${SF_PID:-none}, ba=${BA_PID:-none}, media=$MEDIA_PID, zygote=$ZYGOTE_PID)."

if [ "${ANDROID_NONINTERACTIVE:-0}" != "1" ] && [ -t 0 ]; then
    log "Dropping to interactive Android shell (type 'exit', then run stop_android.sh)."
    exec /system/bin/sh
fi

log "Running in background/detached mode."
# The "Exit to Kindle" app creates this file; start_android.sh acts on exit code 10
EXIT_FLAG=/data/data/com.pw5.exit/files/exit
rm -f "$EXIT_FLAG"

# APKs queued by start_android.sh. Failures are tried again on the next start.
install_queued() {
    for a in /data/apk-queue/*.apk; do
        [ -f "$a" ] || continue
        id="$(cat "${a%.apk}.id")"
        chmod 0644 "$a"
        out="$(/system/bin/pm install -r "$a" 2>&1)"
        case "$out" in
            *Success*) echo "$id" >> /data/.apks-done; log "Installed: $id" ;;
            *) log "Install FAILED: $id: ${out##*pkg: }" ;;
        esac
        rm -f "$a" "${a%.apk}.id"
    done
}

RESTARTS=0
BOOTED=0
while :; do
    sleep 2
    if [ "$BOOTED" = "0" ] && [ "$(/system/bin/getprop sys.boot_completed)" = "1" ]; then
        BOOTED=1
        log "BOOT COMPLETED"
        install_queued &
    fi
    if [ -f "$EXIT_FLAG" ]; then
        rm -f "$EXIT_FLAG"
        log "Exit to Kindle requested"
        exit 10
    fi
    if ! kill -0 "$SM_PID" 2>/dev/null || ! kill -0 "$SF_PID" 2>/dev/null; then
        log "FATAL: servicemanager or surfaceflinger exited"
        exit 1
    fi
    if ! kill -0 "$ZYGOTE_PID" 2>/dev/null; then
        RESTARTS=$((RESTARTS + 1))
        if [ "$RESTARTS" -gt 2 ]; then
            log "FATAL: zygote/system_server keeps crashing, see /data/logcat.txt"
            exit 1
        fi
        log "zygote/system_server exited, restart $RESTARTS/2"
        kill -9 "$MEDIA_PID" 2>/dev/null
        start_media
        start_zygote
    elif ! kill -0 "$MEDIA_PID" 2>/dev/null; then
        log "mediaserver exited, restarting"
        start_media
    fi
done
