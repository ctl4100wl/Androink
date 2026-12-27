#!/bin/sh
# Download the parts of AOSP 8.1 that the PW5 build uses (about 60-80 GB on disk).
set -eu
cd "$(dirname "$0")"
TAG=android-8.1.0_r81
[ -x host/repo ] || { mkdir -p host; curl -fL -o host/repo https://storage.googleapis.com/git-repo-downloads/repo; chmod +x host/repo; }
mkdir -p src && cd src
[ -d .repo/manifests ] || ../host/repo init -u https://android.googlesource.com/platform/manifest -b refs/tags/$TAG --depth=1 -g default,-darwin,-mips --no-clone-bundle </dev/null
mkdir -p .repo/local_manifests
python3 - .repo/manifests/default.xml > .repo/local_manifests/pw5.xml <<'P'
import sys, re, xml.etree.ElementTree as E
drop = re.compile(r'''^(device/(asus|huawei|lge|linaro|sample|google)(/|$)|developers/|docs/|cts$|
 external/(deqp|linux-kselftest|ltp|replicaisland|autotest|adt-infra|toolchain-utils|google-api-services-storage|webrtc_not)$|
 hardware/(intel|marvell|invensense|akm)/?|hardware/qcom/|hardware/google/easel|kernel/tests|
 packages/apps/(Car/|TV$|TvSettings)|packages/experimental|
 prebuilts/(android-emulator|deqp|qemu-kernel|gdb/|abi-dumps/|gcc/linux-x86/host/x86_64-w64)|
 test/(vts(?!-testcase/kernel)|sts)|tools/(adt|base|build|idea|motodev|studio|swt|external)|pdk$)'''.replace("\n ", ""))
print("<manifest>")
for p in E.parse(sys.argv[1]).getroot().iter("project"):
    if drop.match(p.get("path")): print('  <remove-project name="%s"/>' % p.get("name"))
print("</manifest>")
P
../host/repo sync -c --no-tags --no-clone-bundle -j"${JOBS:-12}" --fail-fast
