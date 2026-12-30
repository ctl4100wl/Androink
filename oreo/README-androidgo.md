<p align="center"><img src="https://raw.githubusercontent.com/ctl4100wl/androink/main/docs/banner.png" alt="Androink" width="700"></p>

# AndroidGo: Android 8.1 Go (Kindle Paperwhite 5, fw 5.18.6)

Installs alongside Android 5.1 with its own folder and library entry; only one runs at a time. Boot-tested in QEMU and running on a real Paperwhite 5 (fw 5.18.6) since 2026-12-27.

## Install

1. Copy this folder to `/mnt/us/androidgo/` (~1.8 GB free).
2. Copy `documents/AndroidGo.sh` to `/mnt/us/documents/`.
3. Optional (KUAL): copy `extensions/androidgo/` to `/mnt/us/extensions/`.

Tap **AndroidGo** in the library to start; **Exit to Kindle** returns. First boot takes a few minutes. On crash loops, logs are saved here and the Kindle UI returns.

## Use

- **APKs:** drop 32-bit ARM `.apk` files into `apks/`; they install on next boot.
- **SwiftShader:** used automatically for OpenGL apps. Force it for an app's full window by creating `/data/misc/pw5-gpu/<package>`, or disable globally with `setprop persist.sys.pw5.swiftshader 0`.
- **Memory:** swap uses zram only, never eMMC (reuses the Kindle's 1 GB zram, or adds 256 MB if absent).
- **Display:** partial updates, REGAL for large regions, full clear every 40 page changes and after video. Pass `--log` to the bridge to log refreshes.
- **WebView:** v138 (last for Android 8). Google's `com.google.android.webview` (Android 8.0–9, `arm-v7a`) also works; select it over SSH with:
  `chroot /tmp/android /system/bin/sh -c '. /system/etc/pw5-env.sh; cmd webviewupdate set-webview-implementation com.google.android.webview'`
- **microG:** open settings over SSH with:
  `chroot /tmp/android /system/bin/sh -c '. /system/etc/pw5-env.sh; am start -n com.google.android.gms/org.microg.gms.ui.SettingsActivity'`
  Sign-in, device registration, and push are off by default. Signature spoofing is restricted to microG only.
- **Launcher / UI:** Launcher3 Go (swipe up for apps). Animations are off by default (re-enable in Developer options).
- **Wi-Fi:** shared from the Kindle; pick networks on the Kindle.
- **USB drive mode:** blocked while Android runs — never enable it during a session.
