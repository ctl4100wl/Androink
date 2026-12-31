#!/bin/bash
# Turn the finished AOSP build into dist/android10-pw5.ext4 (usage: build_image.sh [size in MB])
set -euo pipefail
H=$(cd "$(dirname "$0")" && pwd)
P=$(dirname "$H")
O=$H/src/out/target/product/pw5
R=$H/rootfs
KINDLE=${KINDLE:-pw5}          # pw6 after a build with KINDLE=pw6
IMG=$H/dist/android10-$KINDLE.ext4
[ -d "$O/system/framework" ] || { echo "Build Android first (build.sh)"; exit 1; }
# the last build must be for the same Kindle: their kernels speak different binder protocols
B32=$(grep -c '"Binder32bit": *true' "$H/src/out/soong/soong.variables" || true)
[ "$KINDLE:$B32" = pw5:1 ] || [ "$KINDLE:$B32" = pw6:0 ] || { echo "the last build was not for $KINDLE"; exit 1; }
[ -d "$O/system/vendor" ] || { echo "no vendor folder in /system"; exit 1; }
mkdir -p "$H/dist" "$R"

# Remove paths inside the staging folder only; stops if that folder is not set
gone() {
    local f
    for f in "$@"; do rm -rf -- "${R:?}/${f:?}"; done
}

rsync -a --delete --exclude=/system "$O/root/" "$R/"
rsync -a --delete --exclude=/apex "$O/system/" "$R/system/"
# Android's apexd would mount these at every start. Here they simply live at their final place.
rsync -a --delete "$O/system/apex/" "$R/apex/"
[ ! -d "$R/apex/com.android.runtime.debug" ] || { rm -rf "${R:?}/apex/com.android.runtime"; mv "$R/apex/com.android.runtime.debug" "$R/apex/com.android.runtime"; }
[ -x "$R/apex/com.android.runtime/bin/linker" ] || { echo "no linker in the runtime module"; exit 1; }

# These would touch the Kindle's boot, network, power or disks. They must not even be present.
gone init charger res sbin/ueventd sbin/watchdogd sbin/healthd sbin/charger system/etc/init system/vendor/etc/init sepolicy vendor_service_contexts config acct debug_ramdisk
find "${R:?}" -maxdepth 1 \( -name 'init*.rc' -o -name 'ueventd*.rc' -o -name 'fstab.*' \) -delete
for f in netd ndc vold vdc wificond healthd dnsmasq pppd mtpd racoon iptables ip6tables iptables-restore \
         ip6tables-restore iptables-save ip6tables-save ip tc hostapd wpa_supplicant uncrypt update_engine \
         applypatch bootstat bootanimation cameraserver storaged thermalserviced tombstoned incidentd fsck_msdos \
         fsck.f2fs make_f2fs mke2fs make_ext4fs e2fsck resize2fs tune2fs sgdisk blkid secdiscard \
         install-recovery.sh reboot halt poweroff perfprofd fastboot recovery newfs_msdos ashmemd dumpstate atrace ueventd load_policy setenforce vdc art_apex_boot_integrity insmod rmmod modprobe; do
    gone "system/bin/$f" "system/xbin/$f" "system/vendor/bin/$f" "sbin/$f"
done
# The Kindle's kernel cannot be assumed to accept Google's syscall filters for media services
gone system/etc/seccomp_policy system/vendor/etc/seccomp_policy apex/com.android.media/etc/seccomp_policy apex/com.android.media.swcodec system/recovery-from-boot.p
# An older build may have left this: nothing here runs that service, and mediaserver would wait for it
gone system/etc/vintf/manifest/manifest_media_c2_software.xml
# Test-only and useless-here apps
for a in CtsShimPrebuilt CtsShimPrivPrebuilt CompanionDeviceManager; do gone "system/app/$a" "system/priv-app/$a"; done

gone cache etc sdcard vendor default.prop d bugreports
mkdir -p "$R"/{dev,proc,sys,data,mnt,storage,cache,sbin}
ln -s /system/etc "$R/etc"
ln -s /system/vendor "$R/vendor"
ln -s /storage/self/primary "$R/sdcard"
ln -sfn /storage/self/primary "$R/mnt/sdcard"

install -m 0755 "$H/scripts/android-chroot-init.sh" "$R/sbin/android-chroot-init.sh"
install -m 0755 "$H/native/pw5-prop-init" "$R/sbin/pw5-prop-init"
install -m 0755 "$H/native/pw5-dnsproxy" "$R/sbin/pw5-dnsproxy"
install -m 0755 "$H/native/pw5-run" "$H/native/pw5-unshare" "$R/sbin/"
install -m 0755 "$P/dist/pw5-sock-exec" "$P/dist/pw5-daemon-stub" "$R/sbin/"
install -m 0644 "$H/device/pw5/manifest.xml" "$R/system/vendor/manifest.xml"
# Android's init reads /default.prop first; here it goes in front of build.prop
cat "$O/root/default.prop" "$O/system/build.prop" > "$R/system/build.prop"
install -m 0644 "$H/device/pw5/pw5.prop" "$R/system/etc/pw5.prop"
install -D -m 0644 "$P/oreo/device/pw5/wallpaper.png" "$R/system/media/wallpaper.png"
# A tap wakes the screen: on e-ink a sleeping Android looks frozen (pt_mt: PW5 and PW6, fts_ts: the other touch chip of the PW6)
for n in pt_mt fts_ts; do
    printf 'touch.deviceType = touchScreen\ntouch.orientationAware = 1\ntouch.wake = 1\n' > "$R/system/usr/idc/$n.idc"
done
install -D -m 0644 "$H/exit-app/ExitToKindle.apk" "$R/system/app/ExitToKindle/ExitToKindle.apk"
# KOReader, the official Android build (AGPL 3). Android does not unpack the libraries of system apps itself.
KO=koreader-android-arm-v2026.07.1.apk
[ -f "$H/koreader/$KO" ] || curl -fL --create-dirs -o "$H/koreader/$KO" "https://github.com/koreader/koreader/releases/download/v2026.07.1/$KO"
echo "37c5b72202241ee8e85d186b9147534ffde28d39a98981e3e8f794274ee7df93  $H/koreader/$KO" | sha256sum -c --quiet
install -D -m 0644 "$H/koreader/$KO" "$R/system/app/KOReader/KOReader.apk"
python3 -I - "$H/koreader/$KO" "$R/system/app/KOReader/lib/arm" <<'PY'
import os, sys, zipfile
os.makedirs(sys.argv[2], exist_ok=True)
with zipfile.ZipFile(sys.argv[1]) as z:
    for n in z.namelist():
        if n.startswith('lib/armeabi-v7a/') and n.endswith('.so'):
            open(os.path.join(sys.argv[2], os.path.basename(n)), 'wb').write(z.read(n))
PY
# Via browser, not changed. It is not open source and has no fixed download address: put its APK in via/via.apk.
# Without that file the image is built without Via.
if [ -f "$H/via/via.apk" ]; then
    echo "82e8e71f5c8387e829d2310f0c786a99f3f6229c50650921cab2d59c652d3130  $H/via/via.apk" | sha256sum -c --quiet
    install -D -m 0644 "$H/via/via.apk" "$R/system/app/Via/Via.apk"
fi
mkdir -p "$R/system/etc/default-permissions"
cat > "$R/system/etc/default-permissions/koreader.xml" <<'XML'
<?xml version="1.0" encoding="utf-8"?>
<!-- KOReader keeps its settings and books on the shared storage and does not start without it -->
<exceptions>
    <exception package="org.koreader.launcher">
        <permission name="android.permission.READ_EXTERNAL_STORAGE" fixed="false"/>
        <permission name="android.permission.WRITE_EXTERNAL_STORAGE" fixed="false"/>
    </exception>
</exceptions>
XML
chmod 0755 "$R/system/etc/default-permissions"; chmod 0644 "$R/system/etc/default-permissions/koreader.xml"
install -m 0644 "$P"/aosp/cacerts-extra/* "$R/system/etc/security/cacerts/"

# Keep this PC's user name, host name and folders out of the image
"$P/tools/gcc-arm-8.3/bin/arm-linux-gnueabihf-strip" "$R"/sbin/pw5-{dnsproxy,prop-init,run,unshare}
python3 - "$R/system" <<'PY'
import getpass, os, socket, sys
user, host = getpass.getuser().encode(), socket.gethostname().encode()
prop = sys.argv[1] + '/build.prop'
t = open(prop, 'rb').read()
for line in t.splitlines():
    if line.startswith(b'ro.build.user='): user = line.split(b'=')[1]
    if line.startswith(b'ro.build.host='): host = line.split(b'=')[1]
short = b'pw5dev'.ljust(len(user[:6]), b'0')[:len(user[:6])]
t = t.replace(b'ro.build.user=' + user, b'ro.build.user=pw5').replace(b'ro.build.host=' + host, b'ro.build.host=pw5')
open(prop, 'wb').write(t.replace(user[:6], short))
adbd = sys.argv[1] + '/bin/adbd'  # carries the build number, same length on purpose
b = open(adbd, 'rb').read()
open(adbd, 'wb').write(b.replace(b'eng.' + user[:6], b'eng.' + short))
PY

# The environment Android's init would have set
{
    echo 'export PATH=/sbin:/system/sbin:/system/bin:/system/xbin:/vendor/bin:/vendor/xbin'
    sed -n 's/^ *export \([A-Z_]*\) \(.*\)$/export \1=\2/p' "$O/root/init.environ.rc"
} > "$R/system/etc/pw5-env.sh"
grep -q '^export BOOTCLASSPATH=/' "$R/system/etc/pw5-env.sh"
(cd "$R/system/framework" && find . -type f -print0 | sort -z | xargs -0 cat | md5sum) > "$R/system/etc/pw5-build"

USED=$(du -sm "$R" | cut -f1)
SIZE=${1:-$((USED + 1024))}
echo "system: $USED MB, image: $SIZE MB"
rm -f "$IMG.new"
# Android checks ownership: everything must belong to root, so build under fakeroot.
export R IMG SIZE
fakeroot sh -ec 'chown -hR 0:0 "$R"
    chown -R 0:2000 "$R/system/bin" "$R/system/xbin" "$R/system/vendor/bin"
    mke2fs -q -t ext4 -U "${IMAGE_ID:-random}" -O ^orphan_file,^64bit,^metadata_csum,^metadata_csum_seed -d "$R" -L android10 -m 1 -F "$IMG.new" "${SIZE}M"'
e2fsck -fn "$IMG.new"
mv "$IMG.new" "$IMG"
ls -las "$IMG"
