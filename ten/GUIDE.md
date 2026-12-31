# Android 10 for Kindle Paperwhite 5

Android 10 (AOSP, not Go) running in a chroot on the Kindle Paperwhite 5. Starts from the library; **Exit to Kindle** returns.

## Requirements

- **Kindle Paperwhite 5** (11th gen, 2021), kernel `4.9.77-lab126` (refuses to start on other kernels).
- Jailbreak with `sh_integration` or **KUAL**.
- **1.8 GB free** space.
- Recovery method and SSH recommended.

## Install or update with Androink

[Androink](https://github.com/ctl4100wl/androink/releases) is one file that installs and updates Android on the Kindle itself, over Wi-Fi. If you already have Android 10, choose **Update and keep my apps**.

## Install by hand

1. Unzip `Android10-PW5.zip`.
2. Copy `android10`, `documents`, and (optionally, for KUAL) `extensions` to the top level of the Kindle drive, choosing **merge** if prompted.
3. Eject and unplug the Kindle.
4. Tap **Android10** in the library (or launch from KUAL).

Boot takes 1–2 minutes. Android 5.1 and 8.1 from this repo can stay installed, but only one runs at a time.

**Never enable USB drive mode while Android is running** — concurrent writes corrupt the image. The start script blocks drive mode until Android exits cleanly; if it freezes, reboot before connecting to a PC.

## Usage

- **Exit:** open **Exit to Kindle**, tap **EXIT**, wait 1–2 minutes.
- **APKs:** copy 32-bit ARM (`armeabi-v7a`) `.apk` files into `android10/apks`; they install on next boot. No microG or Google apps.
- **Wi-Fi:** connect on the Kindle first; Android shares it as **Kindle Wi-Fi**.
- **Books:** **KOReader** is included.
- **Video:** in NewPipe choose 360p or lower (Settings, Video and audio, Default resolution). Higher ones are too much for the processor.
- **Size of everything:** Settings, Display, Display size.
- **Timeouts:** edit `android10/debug.conf`.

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
- Overwriting `android10-pw5.ext4` wipes your Android apps and data. Androink can update and keep them.
- `SHA256SUMS` is in `android10/` to verify copied files.
