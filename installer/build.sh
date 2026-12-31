#!/bin/bash
# Builds dist/Androink.sh, the one file to copy into the Kindle's documents folder
set -euo pipefail
cd "$(dirname "$0")"
CC=${CC:-../tools/gcc-arm-8.3/bin/arm-linux-gnueabihf-gcc}
F=${FONTS:-../ten/rootfs/system/fonts}       # Roboto from Android, Apache 2.0
[ -f font.h ] || { gcc -o mkfont mkfont.c $(pkg-config --cflags --libs freetype2 2>/dev/null || echo -I/usr/include/freetype2 -lfreetype); ./mkfont "$F/Roboto-Regular.ttf" "$F/Roboto-Bold.ttf" > font.h; }
"$CC" -static -Os -mcpu=cortex-a53 -Wall -Wextra -Wno-format-truncation -s -o androink-ui androink-ui.c
mkdir -p dist
{
    printf '#!/bin/sh\n# Name: Androink\n# Author: Androink\n'
    printf '# Icon: data:image/png;base64,%s\n' "$(base64 -w0 ../ten/art/cover.png)"
    cat installer.sh
    echo '#PAYLOAD'
    gzip -9n < "${UI_BIN:-androink-ui}" | base64
} > "${OUT:-dist/Androink.sh}"
sh -n "${OUT:-dist/Androink.sh}"
ls -la "${OUT:-dist/Androink.sh}"
