#!/bin/bash
# Fresh image: KOReader's first start without and with the storage prompt, the app rule, Settings
cd "$(dirname "$0")/.."; G=qemu/guest.py; U=$PWD/ui/eink; sleep 40
s() { $G "$1" >/dev/null; sleep "$3"; qemu/shot.sh "$U/$2.png"; }
s 'am start -n org.koreader.launcher/.MainActivity' n1-koreader 60
s 'am force-stop org.koreader.launcher; am start -a android.settings.SETTINGS' n2-settings 9
s 'pm clear org.koreader.launcher; pm revoke org.koreader.launcher android.permission.WRITE_EXTERNAL_STORAGE; am start -n org.koreader.launcher/.MainActivity' n3-prompt 12
s 'input tap 618 840' n4-koreader 60
$G 'echo RES; dumpsys activity activities | grep mResumedActivity; logcat -d -b crash | grep -c FATAL; ls /data/media/0/koreader | head -3' | sed -n '/^RES/,$p'
