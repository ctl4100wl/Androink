#!/bin/bash
# Build Android for the Kindle: ./build.sh [make targets]
H=$(cd "$(dirname "$0")" && pwd)
R=$H/host/root
export PATH=$H/host/bin:$H/src/prebuilts/jdk/jdk8/linux-x86/bin:$R/usr/bin:$PATH
export LD_LIBRARY_PATH=$R/usr/lib/x86_64-linux-gnu:$R/lib/x86_64-linux-gnu
export LC_ALL=C ALLOW_MISSING_DEPENDENCIES=true ANDROID_COMPILE_WITH_JACK=false
mkdir -p "$H/host/bin"
ln -sf "$H/src/prebuilts/python/linux-x86/2.7.5/bin/python2.7" "$H/host/bin/python"
ln -sf "$H/src/prebuilts/python/linux-x86/2.7.5/bin/python2.7" "$H/host/bin/python2.7"
mkdir -p "$H/src/device/pw5" && rsync -a --delete "$H/device/pw5/" "$H/src/device/pw5/"
cd "$H/src" || exit 1
. build/envsetup.sh >/dev/null
lunch pw5_go-userdebug || exit 1
make -j"${JOBS:-12}" -k "${@:-systemimage}"
