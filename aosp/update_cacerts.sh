#!/bin/sh
# Collect the Mozilla root certificates that stock Android 5.1 (2015) lacks into
# aosp/cacerts-extra/ under Android's names (<old subject hash>.N). build_image.sh installs them.
# Only the distribution's own ca-certificates package is read, never locally added CAs.
set -eu
A="$(cd "$(dirname "$0")" && pwd)"; STOCK="$A/work/stock/system/etc/security/cacerts"; OUT="$A/cacerts-extra"
SRC="${1:-/usr/share/ca-certificates/mozilla}"
fp() { openssl x509 -in "$1" -noout -fingerprint -sha256; }
[ -n "$(ls "$SRC"/*.crt 2>/dev/null)" ] || { echo "no certificates in $SRC" >&2; exit 1; }
rm -rf "$OUT"; mkdir -p "$OUT"
known="$(for f in "$STOCK"/*; do fp "$f"; done)"
for c in "$SRC"/*.crt; do
    case "$known" in *"$(fp "$c")"*) continue ;; esac
    h="$(openssl x509 -in "$c" -noout -subject_hash_old)"; n=0
    while [ -e "$STOCK/$h.$n" ] || [ -e "$OUT/$h.$n" ]; do n=$((n + 1)); done
    openssl x509 -in "$c" -out "$OUT/$h.$n"
done
chmod 644 "$OUT"/*; ls "$OUT" | wc -l
