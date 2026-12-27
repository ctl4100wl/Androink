#!/bin/bash
# apps.sh: open every app once, print start times, then check for crashes
cd "$(dirname "$0")"
for a in com.android.settings/.Settings com.android.deskclock/.DeskClock com.android.music/.MusicBrowserActivity com.android.gallery3d/.app.GalleryActivity com.android.calculator2/.Calculator com.android.documentsui/.files.FilesActivity org.chromium.webview_shell/.WebViewBrowserActivity com.android.settings/.Settings; do
  ./guest.py -t 35 "am start -W -n $a | grep -E 'TotalTime|Error|timeout'; sleep 2" | grep -E 'TotalTime|Error|timeout|timed' | sed "s#^#$a #"
done
./guest.py -t 30 'logcat -b crash -d -v brief | tail -30; grep -E "ANR in|lowmemorykiller.*Killing|Waiting for service" /data/logcat.txt | cut -c1-160 | tail; grep -c "loaded /system/vendor/lib/egl/libEGL_swift" /data/logcat.txt' | tail -45
