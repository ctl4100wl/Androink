<p align="center"><img src="https://raw.githubusercontent.com/ctl4100wl/androink/main/docs/banner.png" alt="Androink" width="700"></p>

# Android 8.1 Go branch

Android 8.1 Go (AOSP `android-8.1.0_r81`, non-Treble) in a chroot on a jailbroken **Kindle Paperwhite 5** (bellatrix). Android 5.1.1 lives on [`main`](../../tree/main); both can stay installed, but only one runs at a time.

Tested on firmware **5.18.6**, kernel `4.9.77-lab126`. The kernel modules are built for that kernel only.

**Works:** touch, Launcher3, APK installs, Kindle Wi-Fi, WebView 138, microG.
**Doesn't work:** sound, Bluetooth, GPU. Video is slow; battery level may be wrong.
**Known issue:** heavy web pages can run out of RAM and exit back to the Kindle.

## Install

Download `AndroidGo-8.1-PW5.zip` from [releases](../../releases) and follow `GUIDE.md` inside (also [here](oreo/GUIDE.md)).

**Never enable USB drive mode while Android is running.**

## Build

Requires Linux and ~60–80 GB free for the AOSP tree. Untested from a fresh clone:

```sh
./fetch_tools.sh && ./fetch_tools.sh kernel
cd oreo
./fetch_source.sh          # AOSP source -> oreo/src
./fix_python.sh
python3 apply_patches.py   # Kindle patches
python3 get_apps.py        # verifies/places WebView and microG from oreo/prebuilt-dl
./build.sh
for f in native/*.c; do ../tools/gcc-arm-8.3/bin/arm-linux-gnueabihf-gcc -O2 -static -o "${f%.c}" "$f" -lpthread; done
python3 exit-app/build.py
./build_image.sh           # dist/android81-pw5.ext4
./package.sh               # ../androidgo
./release.sh               # ../release/AndroidGo-8.1-PW5.zip
```

WebView and microG are not committed; see `get_apps.py` for expected files and `oreo/NOTICE.txt` for sources.

## Layout

| Path | Description |
|---|---|
| `oreo/apply_patches.py`, `oreo/patches/`, `oreo/java/` | AOSP patches |
| `oreo/device/pw5/` | Device config, packages, defaults |
| `oreo/scripts/` | Start/stop, APK install, chroot init, launcher, KUAL menu |
| `oreo/native/` | Init, `vold`, and DNS stubs |
| `oreo/bridge/` | Dirty-region framebuffer-to-E Ink bridge |
| `oreo/exit-app/` | Exit to Kindle app |
| `oreo/qemu/` | QEMU boot test |
| `modules/`, `prop-init/`, `dist/`, `aosp/cacerts-extra/` | Shared with Android 5.1 |

Other directories belong to the Android 5.1 build and stay because some files are shared.

## Licence

GPL-2.0 (`LICENSE`). Android, WebView, and microG keep their own licences (see `oreo/NOTICE.txt`).
