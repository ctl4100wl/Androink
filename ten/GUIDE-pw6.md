# Android 10 for Kindle Paperwhite 6 (test build)

Untested Android 10 (AOSP, not Go) chroot build for the **Kindle Paperwhite 6**. This version has not been started on a real PW6 yet — expect issues and send back logs.

## Requirements

- **Kindle Paperwhite 6** (12th gen, 2024), firmware **5.19.6**, kernel `5.15.41-lab126` (refuses to start on other kernels).
- Jailbreak with `sh_integration` or **KUAL**.
- **1.8 GB free** space.
- Recovery method and SSH recommended.

## Install or update with Androink

[Androink](https://github.com/ctl4100wl/androink/releases) is one file that installs and updates Android on the Kindle itself, over Wi-Fi. If an earlier test is installed, choose **Update and keep my apps**.

## Install by hand

1. Delete any earlier `android10` folder on the Kindle first. This erases the apps and files in that Android.
2. Unzip `Android10-PW6.zip`.
3. Copy `android10`, `documents`, and (optionally, for KUAL) `extensions` to the top level of the Kindle drive, choosing **merge** if prompted.
4. Eject and unplug the Kindle.
5. Tap **Android10** in the library (or launch from KUAL).

Boot takes 1–2 minutes. If it fails to start within 15 minutes, the Kindle returns automatically.

**Never enable USB drive mode while Android is running** — concurrent writes corrupt the image. The start script blocks drive mode until Android exits cleanly; if it freezes, reboot before connecting to a PC.

## Usage

- **Exit:** open **Exit to Kindle**, tap **EXIT**, wait 1–2 minutes.
- **APKs:** copy 32-bit ARM (`armeabi-v7a`) `.apk` files into `android10/apks`; they install on next boot. No microG or Google apps.
- **Wi-Fi:** connect on the Kindle first; Android shares it as **Kindle Wi-Fi**.
- **Books:** **KOReader** is included.
- **Browser:** **Via** is included.
- **Size of everything:** Settings, Display, Display size.
- **Timeouts:** edit `android10/debug.conf`.

## Logs to send back

Send `android10/logs/` and `android10/start.log` whether it works or fails. If Android froze, reboot before connecting to a PC.

## Not working

Sound, Bluetooth, GPU. Android's Wi-Fi toggle and "Add network" do nothing. Video is slow.

## Troubleshooting

- **Fails to start:** Kindle returns automatically after 15 minutes; check `android10/start.log`.
- **Touch stops:** don't touch the screen for ~15 seconds; the touch guard resets the chip.
- **Sleep:** press the power button. Press it again, or tap the screen, to wake Android, then swipe up.
- **Frozen:** hold the power button to reboot (Android does not auto-start).
- **SSH stop:** `RESTORE_UI=1 /mnt/us/android10/stop_android.sh`
- **Logs:** `android10/logs/` (previous run in `android10/logs.old/`).

## Remove

Exit Android, then delete `android10`, `documents/Android10.sh`, and `extensions/android10`.

## Notes

- Signed with Android's public test keys — don't store sensitive accounts or passwords in it.
- Overwriting `android10-pw6.ext4` wipes your Android apps and data. Androink can update and keep them.
- `SHA256SUMS` is in `android10/` to verify copied files.
