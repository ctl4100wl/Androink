#!/bin/bash
# push.sh FILE /path/in/android : copy a file into the running window
cd "$(dirname "$0")" || exit 1; n=$(stat -c %s "$1"); dd if="$1" of=shot.raw conv=notrunc status=none; sync
./log.sh "echo 3 > /proc/sys/vm/drop_caches; dd if=/dev/block/vdb bs=4096 count=$((n/4096+1)) 2>/dev/null | head -c $n > $2; chmod 755 $2; md5sum $2"; md5sum "$1"
