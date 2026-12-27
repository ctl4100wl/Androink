#!/bin/sh
# Build dist/android51-pw5.ext3 from Google's Android 5.1 image. Run ./fetch_tools.sh first.
# Needs: java 11+, python3, debugfs + mke2fs (e2fsprogs), fakeroot, openssl. No root.
set -eu
cd "$(dirname "$0")"
for c in "${JAVA:-java}" python3 debugfs mke2fs e2fsck fakeroot openssl; do
    command -v "$c" >/dev/null || { echo "Missing: $c" >&2; exit 1; }
done
umask 022
python3 aosp/unpack_stock.py aosp/download/armeabi-v7a-22_r02.zip
python3 aosp/strip_aosp.py
python3 aosp/patch_rootfs.py
python3 aosp/exit-app/build.py
python3 aosp/restore_stock.py
python3 aosp/deodex_apks.py
sh aosp/build_image.sh
echo "Done. Copy the contents of dist/ to the Kindle; see README.md."
