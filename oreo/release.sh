#!/bin/bash
# release.sh: pack ../androidgo (run package.sh first) into a zip that mirrors the Kindle's top folder
set -euo pipefail
H=$(cd "$(dirname "$0")" && pwd); P=$(dirname "$H"); T=$P/release/stage; Z=$P/release/AndroidGo-8.1-PW5.zip
rm -rf -- "${T:?}" "$Z"; mkdir -p "$T"/{androidgo/apks,extensions,source/oreo/exit-app,source/modules}
rsync -a --exclude=documents --exclude=extensions --exclude=apks "$P/androidgo/" "$T/androidgo/"
echo "Put .apk files here (32-bit ARM, Android 8.1). They install when Android starts." > "$T/androidgo/apks/README.txt"
rsync -a "$P/androidgo/documents" "$P/androidgo/extensions" "$T/"
cp "$H/GUIDE.md" "$H/NOTICE.txt" "$T/"
cp "$P/kernel/COPYING" "$T/source/"
rsync -a "$H"/{apply_patches.py,build.sh,build_image.sh,package.sh,release.sh,fetch_source.sh,fix_python.sh,get_apps.py,pw5.prop,GUIDE.md,NOTICE.txt,README-androidgo.md,java,patches,scripts,device} "$T/source/oreo/" --exclude='*.apk' --exclude='*.so'
rsync -a --include='*/' --include='*.c' --include='Makefile' --exclude='*' "$H/bridge" "$H/native" "$T/source/oreo/"
rsync -a "$H/exit-app/build.py" "$H/exit-app/smali" "$T/source/oreo/exit-app/"
rsync -a --exclude='*.mod.c' --include='*/' --include='*.c' --include='*.h' --include=Makefile --exclude='*' "$P"/modules/{ashmem_pw5,vfb_pw5} "$T/source/modules/"
cp "$P/modules/build_modules.sh" "$T/source/modules/"
(cd "$T/androidgo" && sha256sum -c --quiet SHA256SUMS)
if grep -rlaF -e "$(id -un)" -e "$(hostname)" "$T"; then echo "private data found"; exit 1; fi
if find "$T" -name '*.pem' -o -name '*.pk8' -o -name '.git' | grep .; then echo "keys found"; exit 1; fi
(cd "$T" && 7z a -tzip -mx=7 -bso0 -bsp0 "$Z" .)
(cd "$P/release" && sha256sum "$(basename "$Z")" > "$(basename "$Z").sha256")
