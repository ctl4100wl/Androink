# AndroidGo for Kindle Paperwhite 5

Android 8.1 Go chroot for the Kindle Paperwhite 5. Starts from the library; **Exit to Kindle** returns.

**Status:** runs on a real Paperwhite 5. This exact image booted in QEMU but has not been freshly installed on hardware yet.

## Requirements

- **Kindle Paperwhite 5** (11th gen, 2021), tested on firmware 5.18.6.
- Kernel `4.9.77-lab126` (the modules refuse to load on other kernels).
- Jailbreak with `sh_integration` or **KUAL**.
- **1.8 GB free** space.
- Recovery method and SSH recommended.

## Install

1. Unzip `AndroidGo-8.1-PW5.zip`.
2. Copy `androidgo`, `documents`, and (optionally, for KUAL) `extensions` to the top level of the Kindle drive, choosing **merge** if prompted.
3. Eject and unplug the Kindle.
4. Tap **AndroidGo** in the library (or **AndroidGo → Start AndroidGo** in KUAL).

First boot takes a few minutes; later boots take ~1 minute.

**Never enable USB drive mode while Android is running** — concurrent writes corrupt the image. The scripts block drive mode until Android exits cleanly; if it freezes, reboot before connecting to a PC.

## Usage

- **Exit:** open **Exit to Kindle**, tap **EXIT**, wait ~90 seconds.
- **App drawer:** swipe up on the home screen.
- **APKs:** copy 32-bit ARM (`armeabi-v7a`, Android 8.1+) `.apk` files into `androidgo/apks`; they install on next boot.
- **Wi-Fi:** connect on the Kindle first; Android shares the connection.

## Included

- Android 8.1 Go (AOSP), Launcher3, E Ink display bridge.
- WebView 138 (last version for Android 8).
- microG (Google sign-in, device registration, and push are off by default). No Google apps.

## Not working

Sound, Bluetooth, GPU. Battery level may be wrong. Video is slow. Pop-ups turn the surrounding area grey.

## Troubleshooting

- **Fails to start:** check `androidgo/start.log`.
- **Crashes after boot:** check `androidgo/boot.log` and `androidgo/logcat.txt`.
- **Frozen:** hold the power button to reboot (Android does not auto-start).
- **SSH stop:** `sh /mnt/us/androidgo/stop_android.sh`

## Remove

Exit Android, then delete `androidgo`, `documents/AndroidGo.sh`, and `extensions/androidgo`.

## Notes

- Signed with Android's public test keys — don't store sensitive accounts or passwords in it.
- Overwriting `android81-pw5.ext4` wipes your Android apps and data.
- `SHA256SUMS` is in `androidgo/` to verify copied files.
- See `androidgo/README.md` for details; sources are in `source/`.
