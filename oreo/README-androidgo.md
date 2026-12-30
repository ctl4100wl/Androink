<p align="center"><img src="https://raw.githubusercontent.com/ctl4100wl/androink/main/docs/banner.png" alt="Androink" width="700"></p>

# AndroidGo: Android 8.1 Go for the Kindle Paperwhite 5 (firmware 5.18.6)

Lives beside the Android 5.1 version: its own folder, its own library entry. Only one of the two can run at a time.
Boot-tested in an emulator with the Kindle's kernel source and memory size.
**Runs on a real Paperwhite 5** (it reports firmware 5.18.6) since 2026-12-27.

## Install

1. Copy this folder to the Kindle as `/mnt/us/androidgo/` (needs about 1.8 GB free).
2. Copy `documents/AndroidGo.sh` to `/mnt/us/documents/`.
3. Optional, for KUAL: copy `extensions/androidgo/` to `/mnt/us/extensions/`.

Tap **AndroidGo** in the library to start. To leave, open **Exit to Kindle** inside Android.
The first start takes a few minutes. If Android keeps crashing, the logs are saved here and the Kindle screen comes back.

## Use

- **Apps**: put `.apk` files (ARM 32-bit) in `apks/`; they install at the next start.
- **SwiftShader**: apps that use OpenGL get it by themselves. To draw an app's whole window with it, create an empty file
  `/data/misc/pw5-gpu/<package name>` inside Android. To turn it off everywhere: `setprop persist.sys.pw5.swiftshader 0`.
- **Memory**: apps are kept in RAM and zram, and closed only when both are nearly full. Swap never goes to the eMMC: the Kindle's own 1 GB zram is used, or a 256 MB one is added if there is none.
- **Screen**: only changed areas are refreshed, large ones with REGAL. A cleaning flash comes once every 40 page changes and after a video. To log every refresh, run the bridge with `--log`.
- **WebView**: version 138, the last one for Android 8. Google's own (`com.google.android.webview`, the "Android 8.0-9, arm-v7a" APK) also installs as it is; over SSH, choose it with `chroot /tmp/android /system/bin/sh -c '. /system/etc/pw5-env.sh; cmd webviewupdate set-webview-implementation com.google.android.webview'`.
- **microG** stands in for Google Play services. Its settings, over SSH: `chroot /tmp/android /system/bin/sh -c '. /system/etc/pw5-env.sh; am start -n com.google.android.gms/org.microg.gms.ui.SettingsActivity'`; sign-in, device registration and push messages start switched off. Only microG itself may show Google's signature, no other app.
- **Home screen**: Launcher3 Go. Swipe up for all apps.
- **Animations** are off, because the panel is slow. Developer options can turn them on.
- **Wi-Fi**: Android shares the Kindle's connection. Choose networks on the Kindle.
- **Never use USB drive mode while Android runs.** Android blocks it until it has closed cleanly.
