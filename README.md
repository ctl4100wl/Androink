<p align="center"><img src="https://raw.githubusercontent.com/ctl4100wl/androink/main/docs/banner.png" alt="Androink" width="700"></p>

# Androink

Android 5.1.1 (AOSP, API 22) in a chroot on a jailbroken **Kindle Paperwhite 5** (bellatrix). Kindle OS stays intact; Android launches from the library and exits back to it.

Tested only on **firmware 5.18.1**, kernel `4.9.77-lab126`. The kernel modules are built for that kernel only.

**Works:** touch, launcher, nav bar, APK installs, Kindle Wi-Fi, clock, video (slow).
**Doesn't work:** sound, real battery level, Bluetooth, GPU.

## Warnings

- **Never enable USB drive mode while Android is running.** The image lives on the same partition your PC mounts, so concurrent access corrupts it. The scripts block drive mode until Android exits cleanly; if it freezes, reboot before plugging into a PC. USBNetwork is safe.
- Do not run Android's stock `/init` or `netd` on the Kindle — they can reboot the device or break networking. The scripts here replace both.
- Hobby project; keep a recovery method handy.

## Install

Requires a jailbreak, `sh_integration`, ~1.6 GB free space, and ideally SSH.

- **Release:** unzip and merge `android/` and `documents/` into `/mnt/us/`. `extensions/` is an optional KUAL menu.
- **Own build:** copy everything in `dist/` except `documents/` and `extensions/` to `/mnt/us/android/`, and `dist/documents/Android.sh` to `/mnt/us/documents/`.

Eject and tap **Android 5.1** in the library. First boot takes a few minutes and creates a 1 GB swap file.

## Use

- **Exit:** open **Exit to Kindle**, or run `/mnt/us/android/stop_android.sh` over SSH.
- **APKs:** drop Android 5.1-compatible `.apk` files into `/mnt/us/android/apks/`; they install on next boot.
- **Wi-Fi:** managed on the Kindle. Android's Wi-Fi toggle does nothing.
- **NewPipe:** 0.28.8 is the last build for Android 5 (WebM, 240p, ~2–3 fps).
- **ADB:** off by default (unauthenticated root shell on port 5555). Enable for one session with `ANDROID_ADB=1 /mnt/us/android/start_android.sh`.
- **Logs:** `/mnt/us/android/start.log`, `/tmp/android/data/boot.log`, `/tmp/android/data/logcat.txt`.

## Build

Linux with `java` (11+), `python3`, `curl`, `e2fsprogs`, `fakeroot`, `openssl` (no root required):

```sh
./fetch_tools.sh
./build.sh
```

Downloads Google's Android 5.1 emulator image, strips and patches it, and outputs `dist/android51-pw5.ext3`.

Prebuilt ARM binaries and kernel modules are included in `dist/`. To rebuild them:

```sh
./fetch_tools.sh kernel
make -C prop-init install
make -C eink-bridge && cp eink-bridge/pw5-eink-bridge dist/
modules/build_modules.sh
```

## Layout

| Path | Description |
|---|---|
| `aosp/unpack_stock.py` | Unpacks Google's image |
| `aosp/strip_aosp.py` | Removes unused apps/files, sets low-memory config |
| `aosp/patch_rootfs.py` | `libselinux` patch, software rendering, `default.prop` |
| `aosp/restore_stock.py` | Restores framework jar code; patches battery, alarm, Wi-Fi, Ethernet services |
| `aosp/deodex_apks.py` | Restores system app bytecode |
| `aosp/build_image.sh` | Bundles `dist/` and builds the ext3 image |
| `aosp/exit-app/` | Exit to Kindle app (signing key is public on purpose so builds match) |
| `aosp/cacerts-extra/` | Updated Mozilla root CAs (Android 5.1's date from 2015) |
| `scripts/` | Start/stop scripts, APK installer, chroot init, library launcher, KUAL menu |
| `prop-init/` | Stubs for init properties, `netd`, and DNS |
| `eink-bridge/` | Framebuffer-to-E Ink bridge with fast A2 mode for video |
| `modules/` | `ashmem` and virtual framebuffer modules for `4.9.77-lab126` |

## Notes

- Renders into `vfb_pw5`; `pw5-eink-bridge` diffs frames, dithers to greyscale, and switches active video regions to A2 B&W mode.
- Uses the kernel's spare `vndbinder` device so Android never collides with Kindle binder services.
- Exposes a fake `eth0` reported as Wi-Fi whenever the Kindle is online — Kindle interfaces, routes, and firewall stay untouched.
- After 3 crashes, logs are saved and the Kindle UI is restored.

## Licence

GPL-2.0 (`LICENSE`). `ashmem` comes from the Linux kernel. Android images downloaded from Google keep their own licences.
