#!/bin/bash
# build_pw6.sh KERNEL OUT CROSS_COMPILE: ashmem_linux.ko and vfb_pw5.ko for the Paperwhite 6, firmware 5.19.6
#
# KERNEL  gplrelease/linux-5.15.tar.gz inside Amazon's Kindle_src_5.19.6_4832160042.tar.gz, unpacked
# OUT     build folder; must hold .config (the Kindle's /proc/config.gz) and Module.symvers with the
#         symbol checksums of the Kindle's own kernel
# CROSS_COMPILE  GCC 11.3, the version Amazon used
set -euo pipefail
[ $# = 3 ] && [ -f "$2/.config" ] && [ -f "$2/Module.symvers" ] || { sed -n 2,8p "$0"; exit 1; }
H=$(cd "$(dirname "$0")" && pwd); O=$(cd "$2" && pwd); cp "$O/Module.symvers" "$O/kindle.symvers"
M=(make -C "$1" O="$O" ARCH=arm CROSS_COMPILE="$3")
"${M[@]}" olddefconfig modules_prepare
cp "$O/kindle.symvers" "$O/Module.symvers"
for m in ashmem_pw6 vfb_pw6; do "${M[@]}" M="$H/$m" modules; done
