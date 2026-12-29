#!/bin/bash
# Download the parts of AOSP 10 (last public security tag) that the PW5 build uses.
# usage: fetch_source.sh [project paths...]   JOBS=n to change the number of downloads
set -euo pipefail
cd "$(dirname "$0")"
TAG=android-security-10.0.0_r75
[ -x host/repo ] || { mkdir -p host; curl -fL -o host/repo https://storage.googleapis.com/git-repo-downloads/repo; chmod +x host/repo; }
mkdir -p src && cd src
[ -d .repo/manifests ] || ../host/repo init -u https://android.googlesource.com/platform/manifest -b "refs/tags/$TAG" --depth=1 -g default,-darwin,-mips --no-clone-bundle </dev/null
mkdir -p .repo/local_manifests
python3 - .repo/manifests/default.xml > .repo/local_manifests/pw5.xml <<'P'
import sys, re, xml.etree.ElementTree as E
drop = re.compile(r'''^(device/(amlogic|google|linaro|sample|ti)(/|$)|developers/|cts$|pdk$|platform_testing$|
 external/(adt-infra|autotest|deqp|deqp-deps/.*|linux-kselftest|ltp|replicaisland|syzkaller|toolchain-utils|webrtc_not)$|
 hardware/(invensense|ti|nxp|qcom)/?|hardware/google/easel|kernel/tests|
 packages/apps/(Car/|TV$|TvSettings)|
 prebuilts/(android-emulator|qemu-kernel|gdb/|fuchsia_sdk|abi-dumps/|gcc/linux-x86/host/x86_64-w64)|
 test/(vts(?!-testcase)|vti|mlts|mts|suite_harness)|tools/(acloud|adt|idea|motodev|studio|swt)(/|$))'''.replace("\n ", ""))
print("<manifest>")
for p in E.parse(sys.argv[1]).getroot().iter("project"):
    path = p.get("path") or p.get("name")
    if drop.match(path): print('  <remove-project name="%s"/>' % p.get("name"))
print("</manifest>")
P
exec nice -n 10 ionice -c3 ../host/repo sync -c --no-tags --no-clone-bundle -j"${JOBS:-6}" --fail-fast "$@"
