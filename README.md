<p align="center"><img src="https://raw.githubusercontent.com/ctl4100wl/androink/main/docs/banner.png" alt="Androink" width="700"></p>

# Androink

Android 5.1.1 (AOSP, API 22) running in a chroot on a jailbroken **Kindle Paperwhite 5** (bellatrix).
The Kindle's own system stays in place: Android starts from the library and closes back to it.

Made for and tested only on **firmware 5.18.1**, kernel `4.9.77-lab126`. The two kernel modules match that kernel only.

**Works:** touch, launcher, navigation bar, installing APKs, the Kindle's Wi-Fi inside Android, clock, video (slow).
**Does not:** sound, real battery level, Bluetooth, GPU.

## Warnings

- **Never use USB drive mode while Android is open.** The Android image is on the partition your PC would mount, and both writing to it at once destroys it. The scripts block drive mode until Android has closed cleanly. If Android froze, reboot the Kindle *before* connecting it to a PC. USBNetwork is safe.
- Never run Android's own `/init` or `netd` on the Kindle: they can reboot it or cut its network. The scripts here replace both.
- This is a hobby project. Have a way to recover your Kindle.

## Install

You need a jailbreak and `sh_integration` (runs `.sh` files from the library), about 1.6 GB free, and preferably SSH.

**From a release:** unzip it and copy `android/` and `documents/` into the Kindle's main folder (`/mnt/us`), merging with what is there. `extensions/` is an optional KUAL menu.

**From your own build:** copy everything in `dist/` except `documents/` and `extensions/` to `/mnt/us/android/`, then `dist/documents/Android.sh` to `/mnt/us/documents/`.

Eject the Kindle, then tap **Android 5.1** in the library.

The first start takes a few minutes and creates a 1 GB swap file.

## Use

- **Leave:** open **Exit to Kindle** in Android, or run `/mnt/us/android/stop_android.sh` over SSH.
- **Apps:** put `.apk` files in `/mnt/us/android/apks/`; new ones are installed at the next start. They must support Android 5.1.
- **Internet:** choose networks on the Kindle. Android's Wi-Fi switch does nothing.
- **NewPipe:** 0.28.8 is the last version for Android 5. Choose WebM and 240p; expect 2-3 fps.
- **ADB** is off, because it is an open root shell on port 5555. For one run: `ANDROID_ADB=1 /mnt/us/android/start_android.sh`.
- **Logs:** `/mnt/us/android/start.log`, `/tmp/android/data/boot.log`, `/tmp/android/data/logcat.txt`.

## Build

On Linux with `java` (11+), `python3`, `curl`, `e2fsprogs`, `fakeroot` and `openssl`. No root needed.

```sh
./fetch_tools.sh
./build.sh
```

This downloads Google's Android 5.1 emulator image, strips and patches it, and writes `dist/android51-pw5.ext3`.
Ready-made ARM programs and modules are in `dist/`. To rebuild them:

```sh
./fetch_tools.sh kernel
make -C prop-init install
make -C eink-bridge && cp eink-bridge/pw5-eink-bridge dist/
modules/build_modules.sh
```

## What is here

| Path | Purpose |
|---|---|
| `aosp/unpack_stock.py` | unpacks Google's image |
| `aosp/strip_aosp.py` | removes unused apps and files, low-memory settings |
| `aosp/patch_rootfs.py` | libselinux patch, software graphics only, `default.prop` |
| `aosp/restore_stock.py` | puts code back into the framework jars; patches battery, alarms, Wi-Fi and Ethernet services |
| `aosp/deodex_apks.py` | puts code back into the system apps |
| `aosp/build_image.sh` | collects `dist/` and builds the ext3 image |
| `aosp/exit-app/` | the Exit to Kindle app. Its signing key is public on purpose, so all builds match |
| `aosp/cacerts-extra/` | current Mozilla root certificates (Android 5.1's date from 2015) |
| `scripts/` | start, stop, APK install, Android's boot script, library launcher, KUAL menu |
| `prop-init/` | small stand-ins for Android's init properties, netd and DNS |
| `eink-bridge/` | copies Android's screen to the E Ink panel, with a fast mode for video |
| `modules/` | `ashmem` and a virtual framebuffer for the Kindle's kernel |

## How it works

- Android draws into a virtual framebuffer (`vfb_pw5`). `pw5-eink-bridge` finds what changed, dithers it to grey and sends it to the panel. Areas in constant motion switch to the fast black-and-white A2 waveform.
- Android's binder uses the kernel's spare `vndbinder` device, so it never meets the Kindle's own binder services.
- Android sees a pretend `eth0`, reported as Wi-Fi, whenever the Kindle is online. Nothing changes the Kindle's interfaces, routes or firewall.
- If Android crashes three times, its logs are saved and the Kindle UI returns.

## Licence

Code here is GPL-2.0 (`LICENSE`). `ashmem` comes from the Linux kernel. Android itself is downloaded from Google and keeps its own licences.
