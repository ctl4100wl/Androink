#!/bin/bash
# Build Android 10 for the Kindle: ./build.sh [make targets]     JOBS=n to change the load, KINDLE=pw6 for the Paperwhite 6
# ./build.sh prepare only patches the source. After that src/.repo may be deleted to save space; the patches then stay as they are.
H=$(cd "$(dirname "$0")" && pwd)
R=$(cd "$H/.." && pwd)/oreo/host/root
export PATH=$R/usr/bin:$PATH
export LD_LIBRARY_PATH=$R/usr/lib/x86_64-linux-gnu:$R/lib/x86_64-linux-gnu
# In every fingerprint. The default is this PC's user name and the time.
export BUILD_NUMBER=pw5.1 BUILD_USERNAME=pw5 BUILD_HOSTNAME=pw5
export KINDLE=${KINDLE:-pw5}
export LC_ALL=C ALLOW_MISSING_DEPENDENCIES=true
# not this PC's /etc/mke2fs.conf: its newer ext4 features are unknown to Android 10's tools
export MKE2FS_CONFIG=$H/src/system/extras/ext4_utils/mke2fs.conf
mkdir -p "$H/src/device/pw5" && rsync -a --delete "$H/device/pw5/" "$H/src/device/pw5/"
if [ -d "$H/src/.repo" ]; then python3 "$H/apply_patches.py" || exit 1; fi
python3 "$H/get_webview.py" || exit 1
cd "$H/src" || exit 1
# Folders the build must not look into: they need test projects that are not downloaded
for d in tools/asuite tools/tradefederation tools/test test/vts-testcase test/framework; do [ -d "$d" ] && [ ! -e "$d/.find-ignore" ] && touch "$d/.find-ignore"; done
# Some projects include this makefile of the (not downloaded) vendor test suite
V=test/vts/tools/build; [ -e $V/Android.host_config.mk ] || { mkdir -p $V; touch $V/Android.host_config.mk; }
[ "${1:-}" != prepare ] || exit 0
. build/envsetup.sh >/dev/null
lunch pw5-userdebug || exit 1
nice -n 10 build/soong/soong_ui.bash --make-mode -j"${JOBS:-5}" "${@:-systemimage}"
