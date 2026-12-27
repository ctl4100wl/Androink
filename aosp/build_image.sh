#!/bin/sh
# Sync scripts/binaries into dist/ and the rootfs, then build a 4.9-safe ext3 image.
set -eu
P="$(cd "$(dirname "$0")/.." && pwd)"
IMG="$P/dist/android51-pw5.ext3"
for s in start_android stop_android install_apk android-chroot-init; do
    sh -n "$P/scripts/$s.sh"
    install -m 0755 "$P/scripts/$s.sh" "$P/dist/$s.sh"
done
sh -n "$P/scripts/documents/Android.sh"
install -D -m 0755 "$P/scripts/documents/Android.sh" "$P/dist/documents/Android.sh"
install -m 0755 "$P/scripts/android-chroot-init.sh" "$P/aosp/rootfs/sbin/android-chroot-init.sh"
cp -r "$P/scripts/extensions" "$P/dist/"
for b in pw5-prop-init pw5-sock-exec pw5-daemon-stub pw5-dnsproxy; do
    install -m 0755 "$P/dist/$b" "$P/aosp/rootfs/sbin/$b"
done
install -m 0644 "$P"/aosp/cacerts-extra/* "$P/aosp/rootfs/system/etc/security/cacerts/"
# Android checks ownership: everything must belong to root, so build under fakeroot.
rm -f "$IMG.new"
fakeroot sh -c "chown -R 0:0 '$P/aosp/rootfs' && mke2fs -q -t ext3 -O ^orphan_file,^64bit,^metadata_csum,^metadata_csum_seed -d '$P/aosp/rootfs' -L android51 -m 1 -F '$IMG.new' 512M"
e2fsck -fn "$IMG.new"
mv "$IMG.new" "$IMG"
