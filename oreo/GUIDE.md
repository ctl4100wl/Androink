# AndroidGo for Kindle Paperwhite 5: guide

Android 8.1 Go that runs beside the Kindle's own system. You start it from the library, and **Exit to Kindle** brings you back. It is a hobby project: you use it at your own risk.

**Status:** the same Android runs on a real Paperwhite 5. This exact image has been started in an emulator, but not yet installed fresh on a Kindle, so you may be the first.

## Check first

- **Kindle Paperwhite 5 only** (11th generation, 2021). Tested on one, with firmware 5.18.6.
- The two drivers fit only the kernel `4.9.77-lab126`. On other firmware they may refuse to load; Android then does not start.
- The Kindle must be **jailbroken**, and it must be able to run `.sh` files from the library (`sh_integration`) or have **KUAL**.
- **1.8 GB free** on the Kindle.
- Have a way to recover your Kindle, and preferably SSH.

## Install

1. Unzip `AndroidGo-8.1-PW5.zip` on your PC.
2. Connect the Kindle by USB. Copy these three folders to the top level of the Kindle drive, next to the `documents` folder that is already there. If asked, choose **merge**, not replace:
   - `androidgo`
   - `documents`
   - `extensions` (only needed for KUAL)
3. Wait until copying is finished, **eject the Kindle**, and unplug it.
4. Tap **AndroidGo** in the library. In KUAL: AndroidGo, then "Start AndroidGo".

The first start takes a few minutes and the screen may stay still for a while. Later starts take about a minute.

## The one rule

**Never use USB drive mode while Android is running.** The PC and Android would write to the same storage and could destroy it. Android blocks drive mode until it has closed cleanly. If Android freezes, restart the Kindle before you connect it to a PC.

## Everyday use

| You want to | Do this |
|---|---|
| Go back to the Kindle | Open **Exit to Kindle**, tap **EXIT**, wait about a minute and a half |
| See all apps | Swipe up on the home screen |
| Install apps | Put `.apk` files in `androidgo/apks` on the Kindle; they install at the next start |
| Use Wi-Fi | Connect on the Kindle first; Android shares it |

Apps must be 32-bit ARM (`armeabi-v7a`) and support Android 8.1.

## What is inside

- Android 8.1 Go built from source, Launcher3, and a screen driver made for e-ink
- WebView 138, the last version for Android 8
- microG, a free stand-in for Google Play services. Google sign-in, device registration and push messages are off until you turn them on.
- No Google apps are included.

## What does not work

Sound, Bluetooth and the GPU. The battery level may be wrong. Video is slow. Pop-ups turn the screen around them grey.

## If something goes wrong

- **Android does not start:** the Kindle screen should come back by itself. Read `androidgo/start.log`.
- **It starts and then crashes:** see `androidgo/boot.log` and `androidgo/logcat.txt`.
- **Stuck:** hold the power button until the Kindle restarts. Android does not start by itself, so you get the normal Kindle.
- **Over SSH:** `sh /mnt/us/androidgo/stop_android.sh` closes Android and brings the Kindle back.

## Remove it

Exit Android, then delete `androidgo`, `documents/AndroidGo.sh` and `extensions/androidgo`. Your Android apps and their data go with them. Nothing was changed in the Kindle's own system.

## Good to know

- This is a test build signed with Android's public test keys. Do not keep important accounts or passwords in it.
- Updating by copying a new `android81-pw5.ext4` over the old one erases your Android apps and data.
- `SHA256SUMS` in the `androidgo` folder lets you check that the files copied correctly.
- More detail is in `androidgo/README.md`. Source of the drivers, tools and changes is in `source`.
