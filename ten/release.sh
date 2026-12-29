#!/bin/bash
# release.sh: pack ../android10 (run package.sh first) into a zip that mirrors the Kindle's top folder
set -euo pipefail
H=$(cd "$(dirname "$0")" && pwd); P=$(dirname "$H"); T=$P/release/stage10; Z=$P/release/Android10-PW5.zip
rm -rf -- "${T:?}" "$Z"; mkdir -p "$T"/{android10/apks,source/ten,source/oreo,source/modules,source/prop-init,source/aosp}
rsync -a --exclude=documents --exclude=extensions --exclude=apks "$P/android10/" "$T/android10/"
echo "Put .apk files here (32-bit ARM). They install when Android starts." > "$T/android10/apks/README.txt"
rsync -a "$P/android10/documents" "$P/android10/extensions" "$T/"
cp "$H/GUIDE.md" "$H/NOTICE.txt" "$T/"
cp "$P/kernel/COPYING" "$T/source/"
rsync -a "$H"/{PLAN.md,GUIDE.md,NOTICE.txt,apply_patches.py,build.sh,build_image.sh,package.sh,release.sh,fetch_source.sh,java,scripts,device,kindle} "$T/source/ten/"
rsync -a --include='*/' --include='*.c' --include='*.cpp' --include='*.h' --exclude='*' "$H/native" "$T/source/ten/"
rsync -aR --exclude='*.pem' --exclude='*.apk' --exclude=out "$H/./exit-app" "$T/source/ten/"
rsync -a --include='*/' --include='*.c' --include=Makefile --exclude='*' "$P/oreo/bridge" "$T/source/oreo/"
rsync -a --include='*.c' --include=Makefile --exclude='*' "$P/prop-init/" "$T/source/prop-init/"
rsync -a --exclude='*.mod.c' --include='*/' --include='*.c' --include='*.h' --include=Makefile --exclude='*' "$P"/modules/{ashmem_pw5,vfb_pw5} "$T/source/modules/"
cp "$P/modules/build_modules.sh" "$T/source/modules/"
(cd "$T/android10" && mv ../documents . && sha256sum -c --quiet SHA256SUMS && mv documents ..)
if grep -rlaF -e "$(id -un)" -e "$(hostname)" "$T"; then echo "private data found"; exit 1; fi
if find "$T" -name '*.pem' -o -name '*.pk8' -o -name '.git' | grep .; then echo "keys found"; exit 1; fi
(cd "$T" && 7z a -tzip -mx=7 -bso0 -bsp0 "$Z" .)
(cd "$P/release" && sha256sum "$(basename "$Z")" > "$(basename "$Z").sha256")
