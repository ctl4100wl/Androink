#!/bin/bash
# bootwait.sh [fresh]: stop the hidden copy if it runs, start it again, wait until Android is up
cd "$(dirname "$0")" || exit 1
P=$(pgrep -f "file=$PWD/overlay.qcow2"); [ -z "$P" ] || { ./log.sh sync >/dev/null; kill $P; sleep 2; }
rm -f console.log; DISP=none setsid ./window.sh $1 > run.out 2>&1 &
for i in $(seq 60); do sleep 5; grep -q "BOOT COMPLETED" "$(dirname "$0")/console.log" 2>/dev/null && break; done; tail -1 console.log
