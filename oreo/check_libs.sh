#!/bin/bash
# List libraries that something in the staged image needs but that are not there
cd "$(dirname "$0")/rootfs" || exit 1
RE=${READELF:-../../tools/gcc-arm-8.3/bin/arm-linux-gnueabihf-readelf}
find . -type f \( -path '*lib*' -name '*.so' -o -path '*bin/*' \) | while read -r f; do
    "$RE" -d "$f" 2>/dev/null | sed -n "s|.*(NEEDED).*\[\(.*\)\]|\1 $f|p"
done | sort > /dev/shm/need.$$
find . \( -type f -o -type l \) -name '*.so' -printf '%f\n' | sort -u > /dev/shm/have.$$
awk 'NR==FNR{h[$1]=1;next} !h[$1]{m[$1]=m[$1]" "$2} END{for(l in m) print "MISSING " l " needed by" m[l]}' /dev/shm/have.$$ /dev/shm/need.$$ | cut -c1-300 | sort
sed 's/ .*//; /^#/d; /^$/d' system/etc/public.libraries.txt | while read -r l; do grep -qx "$l" /dev/shm/have.$$ || echo "MISSING $l (public library)"; done
rm -f /dev/shm/need.$$ /dev/shm/have.$$
