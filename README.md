<p align="center"><img src="https://raw.githubusercontent.com/ctl4100wl/androink/main/docs/banner.png" alt="Androink" width="700"></p>

# Androink: Android 10 branch

Full Android 10 (AOSP `android-security-10.0.0_r75`, stripped, not Go) in a chroot on a jailbroken **Kindle Paperwhite 5** (bellatrix).

Runs on a real Paperwhite 5 with kernel `4.9.77-lab126` (the kernel modules match that kernel only).

**Works:** touch, an e-ink home screen, Settings, installing apps, Kindle Wi-Fi, web pages, KOReader.
**Doesn't work:** sound, Bluetooth, GPU, microG. Video is slow.

<p align="center"><img src="docs/screenshots.png" alt="Androink 0.3.2 on a Paperwhite 5: lock screen, home, quick settings, recent apps, settings, clock, Via, keyboard, KOReader and NewPipe"></p>

## Install

The easy way is [Androink](installer/README.md): one file that installs, starts and updates Android on the Kindle. Get `Androink.sh` from [releases](../../releases).

By hand: download `Android10-PW5.zip` from [releases](../../releases) and follow `GUIDE.md` inside (also [here](ten/GUIDE.md)).

**Never enable USB drive mode while Android is running.**

## Build

**On GitHub, no PC needed:** open Actions > *Android 10 image* > *Run workflow* and pick the Kindle. The zip and the update file appear under *Artifacts* when it is done. Pushes that change the image build it too, and a tag named `android10-v...` also makes a draft release. In a fork, enable Actions first; Via is taken from this fork's latest release and left out if there is none.

**On your own PC:** Linux with about 100 GB free. [`android10.yml`](.github/workflows/android10.yml) lists the packages to install.

```sh
./fetch_tools.sh ten
cd ten
./fetch_source.sh          # AOSP source -> ten/src
for f in native/*.c; do ../tools/gcc-arm-8.3/bin/arm-linux-gnueabihf-gcc -O2 -static -o "${f%.c}" "$f" -lpthread; done
make -C ../oreo/bridge
python3 exit-app/build.py
./build.sh                 # runs apply_patches.py, then builds
./build_image.sh           # dist/android10-pw5.ext4
./package.sh               # ../android10
./release.sh               # ../release/Android10-PW5.zip
./make_update.sh           # ../release/Android10-PW5-update.tar.gz
```

## Layout

| Path | Description |
|---|---|
| `ten/apply_patches.py`, `ten/java/` | AOSP patches |
| `ten/native/renderengine/` | CPU renderer for SurfaceFlinger (no GPU) |
| `ten/native/` | Init/DNS stubs and touch guard |
| `ten/device/pw5/` | Device config, packages, settings, boot logo |
| `ten/scripts/` | Chroot boot script |
| `ten/kindle/` | Start/stop, APK install, launcher, KUAL menu |
| `ten/exit-app/` | Exit to Kindle app |
| `ten/qemu/`, `ten/ui/`, `ten/uitest/` | QEMU boot/UI tests |
| `installer/` | Androink, the start menu and installer |
| `kdc/` | kindle-kdc by LamEnder (MIT), the fast black and white mode |
| `ten/PLAN.md` | Architecture notes, stripped services, status |
| `modules/bpf_pw5/`, `modules/ion_pw5/` | Optional BPF/ION modules (QEMU-tested only, unused by image) |
| `oreo/bridge/` | E Ink display bridge (shared with Android 8.1) |

Other directories belong to the 5.1 and 8.1 builds and are kept for shared files.

## Licence

GPL-2.0 (`LICENSE`). Android keeps its own licences (see `ten/NOTICE.txt`).
