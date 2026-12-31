#!/bin/bash
# make_update.sh: release/Android10-PW5-update.tar.gz from dist/android10-pw5.ext4 (KINDLE=pw6 for the other one).
# It holds the system without /data. Androink puts it into an installed image and keeps the apps (installer/installer.sh).
# Run package.sh first: the start scripts and modules come from there.
set -euo pipefail
H=$(cd "$(dirname "$0")" && pwd); P=$(dirname "$H"); K=${KINDLE:-pw5}; I=$H/dist/android10-$K.ext4
[ "$K" = pw5 ] && D=$P/android10 || D=$P/android10-$K
T=$P/release/update-$K; O=$P/release/Android10-${K^^}-update.tar.gz
cmp "$I" "$D/android10-$K.ext4"
rm -rf -- "${T:?}"; mkdir -p "$T"/{root,kindle}
for n in $(debugfs -R "ls -p /" "$I" 2>/dev/null | cut -d/ -f6); do
    case "$n" in .|..|lost+found|data|mnt|storage|cache|dev|proc|sys) continue ;; esac     # stay as they are on the Kindle
    if [ "$(debugfs -R "stat /$n" "$I" 2>/dev/null | grep -c 'Type: symlink')" = 1 ]; then
        ln -s "$(debugfs -R "stat /$n" "$I" 2>/dev/null | sed -n 's/^Fast link dest: "\(.*\)"$/\1/p')" "$T/root/$n"
    else debugfs -R "rdump /$n $T/root" "$I" 2>&1 | grep -vE "^debugfs|changing ownership" || true; fi
done
[ -x "$T/root/system/bin/app_process32" ] && [ -L "$T/root/vendor" ] && [ -f "$T/root/sbin/android-chroot-init.sh" ]
rsync -a --exclude="*.ext4" --exclude=apks --exclude=documents --exclude=extensions --exclude=SHA256SUMS "$D/" "$T/kindle/"
rsync -a "$D/documents" "$D/extensions" "$T/"
(cd "$T" && find root -type f -print0 | sort -z | xargs -0 sha256sum > SUMS)
printf 'model=%s\nmb=%s\nlinks=%s\n' "${K#pw}" "$(du -sm "$T/root" | cut -f1)" "$(find "$T/root" -type l | wc -l)" > "$T/info"
export T O
# the same owners as in build_image.sh
fakeroot sh -ec 'chown -hR 0:0 "$T"; chown -R 0:2000 "$T/root/system/bin" "$T/root/system/xbin" "$T/root/system/vendor/bin"
    tar --numeric-owner --sort=name -C "$T" -cf - info SUMS kindle documents extensions root | gzip -9n > "$O"'
if [ -z "${CI:-}" ]; then   # a build server has no private names
# The public address of the project holds the account's name; nothing else may
for f in $(grep -rlaF -e "$(id -un)" -e "$(hostname)" "$T"); do
    if sed -E 's#(github|raw\.githubusercontent)\.com/[a-z0-9]+/[Aa]ndroink##g' "$f" | grep -qaF -e "$(id -un)" -e "$(hostname)"; then echo "private data found: $f"; exit 1; fi
done
fi
(cd "$P/release" && sha256sum "$(basename "$O")" > "$O.sha256"); cat "$T/info"; ls -la "$O"
rm -rf -- "${T:?}"
