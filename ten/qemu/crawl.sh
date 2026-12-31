#!/bin/bash
# Open every exported screen of Settings, the permission manager and the installer; print the ones that crash
cd "$(dirname "$0")/.."; G=qemu/guest.py
$G 'cat > /data/local/tmp/crawl.sh <<"X"
svc power stayon true; input keyevent 224; wm dismiss-keyguard; settings put global hide_error_dialogs 1; logcat -b crash -c
for p in com.android.settings com.android.permissioncontroller com.android.packageinstaller; do
 pm dump $p | sed -n "/^Activity Resolver/,/^Receiver Resolver/p" | grep -oE "$p/[A-Za-z0-9_.\$]+" | sort -u
done > /data/local/tmp/list
for a in $(cat /data/local/tmp/list); do
 case $a in *Shutdown*|*Factory*|*FallbackHome*|*Reset*|*CryptKeeper*) continue;; esac
 n0=$(logcat -d -b crash | grep -c FATAL); am start --activity-clear-task -f 0x10008000 -d package:org.koreader.launcher --es android.intent.extra.PACKAGE_NAME org.koreader.launcher -n "$a" >/dev/null 2>&1 || true
 sleep 2.5; n1=$(logcat -d -b crash | grep -c FATAL); [ $n1 -gt $n0 ] && echo "CRASH $a"
done; settings put global hide_error_dialogs 0; echo CRAWLED
X
sh /data/local/tmp/crawl.sh > /data/local/tmp/crawl.out 2>&1 &' >/dev/null
for i in $(seq 200); do sleep 10; $G 'tail -1 /data/local/tmp/crawl.out' | grep -q '^CRAWLED' && break; done
$G 'wc -l < /data/local/tmp/list; cat /data/local/tmp/crawl.out; echo CAUSES; logcat -d -b crash -v brief | grep -E "Caused by|Exception:" | sed "s/^[^:]*: //" | sort | uniq -c'
