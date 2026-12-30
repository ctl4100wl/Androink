<p align="center"><img src="https://raw.githubusercontent.com/ctl4100wl/androink/main/docs/banner.png" alt="Androink" width="700"></p>

# Android 8.1 Go branch

Android 8.1 Go (AOSP `android-8.1.0_r81`, no Treble) running in a chroot on a jailbroken **Kindle Paperwhite 5** (bellatrix), beside the Kindle's own system.
The Android 5.1.1 version is on the [`main`](../../tree/main) branch. Both can be installed, but only one can run at a time.

Runs on a real Paperwhite 5 with firmware 5.18.6, kernel `4.9.77-lab126`. The two kernel modules match that kernel only.

**Works:** touch, Launcher3, installing APKs, the Kindle's Wi-Fi inside Android, WebView 138, microG.
**Does not:** sound, Bluetooth, GPU. Video is slow and the battery level may be wrong.

**Known problem:** a very heavy web page can use up the memory. Android then closes and the Kindle screen comes back.

## Install

Download `AndroidGo-8.1-PW5.zip` from the [releases](../../releases) and follow `GUIDE.md` inside it (also [here](oreo/GUIDE.md)).

**Never use USB drive mode while Android is running.** The PC and Android would write to the same storage and could destroy it.

## Build

Needs Linux and a lot of disk space: the Android source alone is about 60-80 GB. These are the steps used here, not tried yet from a fresh clone.

```sh
./fetch_tools.sh && ./fetch_tools.sh kernel
cd oreo
./fetch_source.sh          # Android source, into oreo/src
./fix_python.sh
python3 apply_patches.py   # the changes for the Kindle
python3 get_apps.py        # checks and places WebView and microG from oreo/prebuilt-dl
./build.sh
for f in native/*.c; do ../tools/gcc-arm-8.3/bin/arm-linux-gnueabihf-gcc -O2 -static -o "${f%.c}" "$f" -lpthread; done
python3 exit-app/build.py
./build_image.sh           # dist/android81-pw5.ext4
./package.sh               # ../androidgo, ready for the Kindle
./release.sh               # ../release/AndroidGo-8.1-PW5.zip
```

WebView and microG are not in this repository. `get_apps.py` lists the exact files it expects, and `NOTICE.txt` where they come from.

## What is here

| Path | Purpose |
|---|---|
| `oreo/apply_patches.py`, `oreo/patches/`, `oreo/java/` | changes to Google's source |
| `oreo/device/pw5/` | the Kindle as an Android device: packages, settings |
| `oreo/scripts/` | start, stop, APK install, Android's boot script, library launcher, KUAL menu |
| `oreo/native/` | small stand-ins for Android's init, vold and DNS |
| `oreo/bridge/` | copies Android's screen to the E Ink panel, refreshing only what changed |
| `oreo/exit-app/` | the Exit to Kindle app |
| `oreo/qemu/` | boot test in an emulator |
| `modules/`, `prop-init/`, `dist/`, `aosp/cacerts-extra/` | shared with the Android 5.1 version |

The rest of the folders belong to the Android 5.1 build and are kept because some of its files are used here.

## Licence

Code here is GPL-2.0 (`LICENSE`). Android, WebView and microG keep their own licences, see `oreo/NOTICE.txt`.
