#!/bin/bash
# The tree's scripts want /usr/bin/python (Python 2). Use the one from PATH (build.sh provides it).
cd "$(dirname "$0")/src" || exit 1
for d in prebuilts/clang prebuilts/gcc prebuilts/misc prebuilts/build-tools prebuilts/sdk build system frameworks external packages development libcore art bionic hardware tools; do
    [ -d $d ] || continue
    find $d -name .git -prune -o -type f -perm -u+x -size -400k -print0
done | xargs -0 grep -lIE -m1 '^#! ?/usr/bin/python(2|2\.7)?( |$)' 2>/dev/null | while read -r f; do
    # an env shebang takes no arguments, so options such as -u or -B are dropped
    sed -i -E '1s@^#! ?/usr/bin/python(2|2\.7)?( .*)?$@#!/usr/bin/env python@' "$f" && echo "$f"
done
