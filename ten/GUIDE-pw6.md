# Android 10 for Kindle Paperwhite 6: test build

Android 10 (AOSP, not Go) that runs beside the Kindle's own system. You start it from the library, and **Exit to Kindle** brings you back. **This image has never been started on a Paperwhite 6.** It is a test build: something will probably not work, and the logs are what is needed. You use it at your own risk.

## Check first

- **Kindle Paperwhite 6 only** (12th generation, 2024), firmware **5.19.6**, kernel `5.15.41-lab126`. It stops by itself on another kernel.
- The Kindle must be **jailbroken**, and able to run `.sh` files from the library (`sh_integration`) or have **KUAL**.
- **1.8 GB free** on the Kindle.
- Have a way to recover your Kindle, and preferably SSH.

## Install

1. **Remove any earlier `android10` folder from the Kindle first**, then unzip `Android10-PW6.zip` on your PC.
2. Connect the Kindle by USB. Copy these three folders to the top level of the Kindle drive. If asked, choose **merge**, not replace:
   - `android10`
   - `documents`
   - `extensions` (only needed for KUAL)
3. Wait until copying is finished, **eject the Kindle**, and unplug it.
4. Tap **Android10** in the library, or use KUAL.

Starting takes one to two minutes. If nothing happens for 15 minutes, the Kindle comes back by itself.

## The one rule

**Never use USB drive mode while Android is running.** The PC and Android would write to the same storage and could destroy it. The start script blocks drive mode until Android has closed. If Android freezes, restart the Kindle before you connect it to a PC.

## Everyday use

| You want to | Do this |
|---|---|
| Go back to the Kindle | Open **Exit to Kindle**, tap **EXIT**, wait a minute or two for the Kindle's home screen |
| Install apps | Put `.apk` files in `android10/apks` on the Kindle; they install at the next start |
| Use Wi-Fi | Connect on the Kindle first; Android shares it as "Kindle Wi-Fi" |
| Change the time limits | Edit `android10/debug.conf` |

Apps must be 32-bit ARM (`armeabi-v7a`). There is no microG and no Google app.

## Send back after the test

The folder `android10/logs` and the file `android10/start.log`, also when it worked. Restart the Kindle before you connect it to a PC if Android froze.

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
- Copying a new `android10-pw6.ext4` over the old one erases your Android apps and data.
- `SHA256SUMS` in `android10` lets you check that the files copied correctly.
