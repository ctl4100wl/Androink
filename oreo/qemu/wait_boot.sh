#!/bin/bash
# Wait until the emulated Android has booted or given up (at most $1 seconds), then summarise
cd "$(dirname "$0")" || exit 1
E=$((SECONDS + ${1:-560}))
while [ $SECONDS -lt $E ]; do
    grep -q 'BOOT COMPLETED\|android init ended\|restart 1/2' console.log 2>/dev/null && break
    sleep 4
done
grep 'android-chroot\|GUEST' console.log | tail -4 | cut -c1-160
