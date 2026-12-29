#!/bin/bash
# package.sh: put everything the Kindle needs into ../android10 (5.1's ../dist and 8.1's ../androidgo are not touched)
set -e
H=$(cd "$(dirname "$0")" && pwd); P=$(dirname "$H"); D=$P/android10
mkdir -p "$D"/{apks,documents,extensions}
cp "$P"/dist/{ashmem_linux.ko,vfb_pw5.ko} "$D/"
"$P/tools/gcc-arm-8.3/bin/arm-linux-gnueabihf-strip" --strip-debug "$D"/*.ko  # drops this PC's paths
cp "$P/oreo/bridge/pw5-eink-bridge" "$H/native/pw5-touch-guard" "$D/"
cp "$H"/kindle/{start_android.sh,stop_android.sh,install_apk.sh,debug.conf} "$D/"
cp "$H/kindle/documents/Android10.sh" "$D/documents/"
rsync -a --delete "$H/kindle/extensions/" "$D/extensions/"
[ ! -f "$H/kindle/README.md" ] || cp "$H/kindle/README.md" "$D/"
cp --sparse=always "$H/dist/android10-pw5.ext4" "$D/"
chmod 755 "$D"/*.sh "$D/pw5-eink-bridge" "$D/pw5-touch-guard" "$D/documents/Android10.sh"
(cd "$D" && sha256sum android10-pw5.ext4 *.ko pw5-eink-bridge pw5-touch-guard *.sh debug.conf documents/* > SHA256SUMS)
ls -las "$D"
