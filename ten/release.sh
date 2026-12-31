#!/bin/bash
# release.sh: pack ../android10, or ../android10-pw6 with KINDLE=pw6 (run package.sh first), into a zip that mirrors the Kindle's top folder
set -euo pipefail
H=$(cd "$(dirname "$0")" && pwd); P=$(dirname "$H"); T=$P/release/stage10; K=${KINDLE:-pw5}; Z=$P/release/Android10-${K^^}.zip
[ "$K" = pw5 ] && D=$P/android10 || D=$P/android10-$K
rm -rf -- "${T:?}" "$Z"; mkdir -p "$T"/{android10/apks,source/ten,source/oreo,source/modules,source/prop-init,source/aosp,source/kdc}
rsync -a --exclude=documents --exclude=extensions --exclude=apks "$D/" "$T/android10/"
echo "Put .apk files here (32-bit ARM). They install when Android starts." > "$T/android10/apks/README.txt"
rsync -a "$D/documents" "$D/extensions" "$T/"
cp "$H/NOTICE.txt" "$T/"
[ "$K" = pw5 ] && cp "$H/GUIDE.md" "$T/" || cp "$H/GUIDE-$K.md" "$T/GUIDE.md"
if [ -f "$P/kernel/COPYING" ]; then cp "$P/kernel/COPYING" "$T/source/"; else cp "$P/LICENSE" "$T/source/COPYING"; fi
rsync -a "$H"/{PLAN.md,GUIDE*.md,NOTICE.txt,apply_patches.py,get_webview.py,build.sh,build_image.sh,package.sh,release.sh,make_update.sh,fetch_source.sh,art,java,scripts,device,kindle} "$T/source/ten/"
rsync -a --include='*/' --include='*.c' --include='*.cpp' --include='*.h' --exclude='*' "$H/native" "$T/source/ten/"
rsync -aR --exclude='*.pem' --exclude='*.apk' --exclude=out "$H/./exit-app" "$T/source/ten/"
rsync -a --include='*/' --include='*.c' --include=Makefile --exclude='*' "$P/oreo/bridge" "$T/source/oreo/"
rsync -a --include='*.c' --include=Makefile --exclude='*' "$P/prop-init/" "$T/source/prop-init/"
rsync -a --exclude='*.mod.c' --include='*/' --include='*.c' --include='*.h' --include=Makefile --exclude='*' "$P"/modules/{ashmem_$K,vfb_$K} "$T/source/modules/"
rsync -a --exclude=.git --exclude='*.o' "$P/kdc/" "$T/source/kdc/"
cp "$P"/modules/build_*.sh "$T/source/modules/"
(cd "$T/android10" && mv ../documents . && sha256sum -c --quiet SHA256SUMS && mv documents ..)
if [ -z "${CI:-}" ]; then   # a build server has no private names
# The public address of the project holds the account's name; nothing else may
for f in $(grep -rlaF -e "$(id -un)" -e "$(hostname)" "$T"); do
    if sed -E 's#(github|raw\.githubusercontent)\.com/[a-z0-9]+/[Aa]ndroink##g' "$f" | grep -qaF -e "$(id -un)" -e "$(hostname)"; then echo "private data found: $f"; exit 1; fi
done
fi
if find "$T" -name '*.pem' -o -name '*.pk8' -o -name '.git' | grep .; then echo "keys found"; exit 1; fi
(cd "$T" && 7z a -tzip -mx=5 -bso0 -bsp0 "$Z" .)
(cd "$P/release" && sha256sum "$(basename "$Z")" > "$(basename "$Z").sha256")
