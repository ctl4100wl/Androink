#!/bin/bash
# package.sh: put everything the Kindle needs into ../android10 (5.1's ../dist and 8.1's ../androidgo are not touched)
set -e
H=$(cd "$(dirname "$0")" && pwd); P=$(dirname "$H"); K=${KINDLE:-pw5}
[ "$K" = pw5 ] && D=$P/android10 || D=$P/android10-$K
IMG=android10-$K.ext4
mkdir -p "$D"/{apks,documents,extensions}
[ "$K" = pw6 ] && M=$P/pw6/dist || M=$P/dist
cp "$M"/{ashmem_linux.ko,vfb_pw5.ko} "$D/"
"$P/tools/gcc-arm-8.3/bin/arm-linux-gnueabihf-strip" --strip-debug "$D"/*.ko  # drops this PC's paths
cp "$P/oreo/bridge/pw5-eink-bridge" "$H/native/pw5-touch-guard" "$D/"
cp "$H"/kindle/{start_android.sh,stop_android.sh,install_apk.sh,debug.conf} "$D/"
cp "$H/kindle/documents/Android10.sh" "$D/documents/"
rsync -a --delete "$H/kindle/extensions/" "$D/extensions/"
[ "$K" = pw5 ] && cp "$H/kindle/README.md" "$D/" || cp "$H/GUIDE-$K.md" "$D/README.md"
cp --sparse=always "$H/dist/$IMG" "$D/"
chmod 755 "$D"/*.sh "$D/pw5-eink-bridge" "$D/pw5-touch-guard" "$D/documents/Android10.sh"
(cd "$D" && sha256sum "$IMG" *.ko pw5-eink-bridge pw5-touch-guard *.sh debug.conf documents/* > SHA256SUMS)
ls -las "$D"
