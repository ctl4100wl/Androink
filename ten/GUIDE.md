# Android 10 for Kindle Paperwhite 5: guide

Android 10 (AOSP, not Go) that runs beside the Kindle's own system. You start it from the library, and **Exit to Kindle** brings you back. This is a hobby project, signed with test keys: you use it at your own risk.

## Check first

- **Kindle Paperwhite 5 only** (11th generation, 2021), with kernel `4.9.77-lab126`. Android does not start with another kernel.
- The Kindle must be **jailbroken**, and able to run `.sh` files from the library (`sh_integration`) or have **KUAL**.
- **1.8 GB free** on the Kindle.
- Have a way to recover your Kindle, and preferably SSH.

## Install or update with Androink

[Androink](https://github.com/ctl4100wl/androink/releases) is one file that does this on the Kindle, over Wi-Fi. If you already have Android 10, choose **Update and keep my apps** there. To do it by hand:

## Install by hand

1. Unzip `Android10-PW5.zip` on your PC.
2. Connect the Kindle by USB. Copy these three folders to the top level of the Kindle drive. If asked, choose **merge**, not replace:
   - `android10`
   - `documents`
   - `extensions` (only needed for KUAL)
3. Wait until copying is finished, **eject the Kindle**, and unplug it.
4. Tap **Android10** in the library, or use KUAL.

Starting takes one to two minutes. Android 5.1 and 8.1 from this project can stay installed, but only one can run at a time.

## The one rule

**Never use USB drive mode while Android is running.** The PC and Android would write to the same storage and could destroy it. The start script blocks drive mode until Android has closed. If Android freezes, restart the Kindle before you connect it to a PC.

## Everyday use

| You want to | Do this |
|---|---|
| Go back to the Kindle | Open **Exit to Kindle**, tap **EXIT**, wait a minute or two for the Kindle's home screen |
| Install apps | Put `.apk` files in `android10/apks` on the Kindle; they install at the next start |
| Use Wi-Fi | Connect on the Kindle first; Android shares it as "Kindle Wi-Fi" |
| Read books | Open **KOReader**; it is included |
| Watch videos | In NewPipe, choose 360p or lower: Settings, Video and audio, Default resolution |
| Make everything smaller or bigger | Settings, Display, Display size |
| Change the time limits | Edit `android10/debug.conf` |

Apps must be 32-bit ARM (`armeabi-v7a`). There is no microG and no Google app.

## What does not work

Sound, Bluetooth and the GPU. Android's Wi-Fi switch and "Add network" do nothing. Video is slow.

## If something goes wrong

- **Android does not start:** after 15 minutes the Kindle comes back by itself. Read `android10/start.log`.
- **Touch stops:** keep your fingers off the screen for about 15 seconds. The touch chip sometimes reports a finger that is not there; a small guard then resets it.
- **Stuck:** hold the power button until the Kindle restarts. Android does not start by itself.
- **Over SSH:** `RESTORE_UI=1 /mnt/us/android10/stop_android.sh`
- **Logs:** `android10/logs`, and `android10/logs.old` for the run before.

## Remove it

Exit Android, then delete `android10`, `documents/Android10.sh` and `extensions/android10`. Nothing was changed in the Kindle's own system.

## Good to know

- Signed with Android's public test keys. Do not keep important accounts or passwords in it.
- Copying a new `android10-pw5.ext4` over the old one erases your Android apps and data. Androink can update and keep them.
- `SHA256SUMS` in `android10` lets you check that the files copied correctly.
