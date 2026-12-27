#!/bin/bash
# put.sh FILE PATH_IN_IMAGE [MODE]: replace one file in the image, for quick tests (emulator off)
I=$(dirname "$0")/../dist/android81-pw5.ext4
debugfs -w -R "rm $2" "$I" 2>/dev/null
debugfs -w -R "write $1 $2" "$I" 2>&1 | grep -v '^debugfs\|Allocated'
for f in "mode 010${3:-0755}" "uid 0" "gid 0"; do debugfs -w -R "sif $2 $f" "$I" 2>/dev/null; done
debugfs -R "stat $2" "$I" 2>/dev/null | sed -n '1p;3p'
