# android5onpw5: Android 10 branch

Full Android 10 (AOSP `android-security-10.0.0_r75`, stripped, not Go) running in a chroot on a jailbroken **Kindle Paperwhite 5** (bellatrix), beside the Kindle's own system.
Android 5.1.1 is on [`main`](../../tree/main) and Android 8.1 Go on [`android-8`](../../tree/android-8). All can be installed, but only one can run at a time.

**This is an early debug build.** It runs on a real Paperwhite 5 with kernel `4.9.77-lab126`. The two kernel modules match that kernel only.

**Works:** touch, Launcher3 with Recents, Settings, the Kindle's Wi-Fi inside Android, web pages.
**Does not:** sound, Bluetooth, GPU, microG. Video is slow.

## Install

Download `Android10-PW5.zip` from the [releases](../../releases) and follow `GUIDE.md` inside it (also [here](ten/GUIDE.md)).

**Never use USB drive mode while Android is running.** The PC and Android would write to the same storage and could destroy it.

## Build

Needs Linux and a lot of disk space for the Android source. These are the steps used here, not tried yet from a fresh clone. `ten/build.sh` expects build libraries that this PC keeps in `oreo/host/root`; install the usual AOSP build packages instead.

```sh
./fetch_tools.sh && ./fetch_tools.sh kernel
cd ten
./fetch_source.sh          # Android source, into ten/src
for f in native/*.c; do ../tools/gcc-arm-8.3/bin/arm-linux-gnueabihf-gcc -O2 -static -o "${f%.c}" "$f" -lpthread; done
make -C ../oreo/bridge
python3 exit-app/build.py
./build.sh                 # applies apply_patches.py, then builds
./build_image.sh           # dist/android10-pw5.ext4
./package.sh               # ../android10, ready for the Kindle
./release.sh               # ../release/Android10-PW5.zip
```

## What is here

| Path | Purpose |
|---|---|
| `ten/apply_patches.py`, `ten/java/` | changes to Google's source |
| `ten/native/renderengine/` | SurfaceFlinger drawing on the CPU; the Kindle has no GPU |
| `ten/native/` | small stand-ins for Android's init and DNS, and the touch guard |
| `ten/device/pw5/` | the Kindle as an Android device: packages, settings, boot logo |
| `ten/scripts/` | Android's boot script |
| `ten/kindle/` | start, stop, APK install, library launcher, KUAL menu |
| `ten/exit-app/` | the Exit to Kindle app |
| `ten/qemu/`, `ten/ui/`, `ten/uitest/` | boot tests in an emulator, hidden or in a window |
| `ten/PLAN.md` | how it works, what was removed and why, what is next |
| `modules/bpf_pw5/`, `modules/ion_pw5/` | BPF and ION for the Kindle's kernel. Tested in an emulator only; the image does not use them |
| `oreo/bridge/` | copies Android's screen to the E Ink panel, shared with Android 8.1 |

The other folders belong to the Android 5.1 and 8.1 builds and are kept because some of their files are used here.

## Licence

Code here is GPL-2.0 (`LICENSE`). Android keeps its own licences, see `ten/NOTICE.txt`.
