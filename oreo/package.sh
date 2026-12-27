#!/bin/bash
# package.sh: put everything the Kindle needs into ../androidgo (the 5.1 files in ../dist are not touched)
set -e
H=$(cd "$(dirname "$0")" && pwd); P=$(dirname "$H"); D=$P/androidgo
mkdir -p "$D/apks" "$D/documents" "$D/extensions"
cp "$P"/dist/{ashmem_linux.ko,vfb_pw5.ko} "$D/"
"$P/tools/gcc-arm-8.3/bin/arm-linux-gnueabihf-strip" --strip-debug "$D"/*.ko  # drops this PC's paths
make -s -C "$P/oreo/bridge" && cp "$P/oreo/bridge/pw5-eink-bridge" "$D/"
cp "$H"/scripts/{start_android.sh,stop_android.sh,install_apk.sh} "$D/"
cp "$H/scripts/documents/AndroidGo.sh" "$D/documents/"
rsync -a --delete "$H/scripts/extensions/" "$D/extensions/"
cp "$H/README-androidgo.md" "$D/README.md"
cp --sparse=always "$H/dist/android81-pw5.ext4" "$D/"
chmod 755 "$D"/*.sh "$D/pw5-eink-bridge" "$D/documents/AndroidGo.sh"
(cd "$D" && sha256sum android81-pw5.ext4 *.ko pw5-eink-bridge *.sh > SHA256SUMS)
ls -las "$D"
