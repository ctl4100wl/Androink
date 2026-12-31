# Android 10 (PW5) notes

Stripped AOSP 10 (`android-security-10.0.0_r75`, not Go) built on top of the fixes, scripts, and test setup from `../oreo`. Swap uses zram only (never eMMC); never run while USB drive mode is active.

## Constraints

| Area | Android 10 CDD | Kindle PW5 |
|---|---|---|
| RAM (32-bit, screen size) | 896 MB (416 MB only for small qHD) | 474 MB |
| Graphics | OpenGL ES 1.1 / 2.0 | No GPU; CPU compositor, SwiftShader for apps |
| `lmkd` pressure | PSI or vmpressure | Neither configured; polls `/proc/meminfo` |
| SELinux / seccomp | Required | Reported disabled |
| eBPF | Android 9+ launch devices on 4.9+ | Optional (`../modules/bpf_pw5`) |
| APEX | Flattened allowed on 10 | Plain dirs (no loop devices or dm-verity) |
| Binder | 64-bit interface for new devices | 32-bit interface (still in AOSP 10) |

## Required services and workarounds

| Component | Without it | Handling |
|---|---|---|
| `apexservice` (`apexd`) | PackageManager throws | `java/Pw5Stubs.java` |
| `netd`, `dnsresolver` | `system_server` hangs | `java/Pw5Stubs.java` (Kindle keeps networking) |
| `vold`, `storaged` | Retry loop every second, no storage | `java/Pw5Stubs.java` (built-in storage only) |
| Health HAL | BatteryService hangs | Reads from `/sys` |
| Suspend HAL | PowerManager hangs | No-op (Kindle manages sleep) |
| SurfaceFlinger GLES 2 | Aborts | `native/renderengine` CPU renderer |
| `installd`, `keystore`, `servicemanager`, `hwservicemanager`, `logd`, `lmkd` | Blocks boot | Started by init script |
| `idmap2d` | Overlays fail | Running |
| `ashmemd` | Shared memory fails | Omitted; apps open `/dev/ashmem` directly |
| Installer, PermissionController, ExtServices, ExtShared, WebView | PM throws / apps crash | Included |
| `/apex/*`, bootstrap linker | Nothing executes | Plain dirs placed by `build_image.sh` |
| `zygote`, `usap_pool_primary` sockets | Zygote exits | `native/pw5-unshare.c` + init script |
| Hardware bitmaps | Launcher crashes on 2nd boot | Patched to software bitmaps in `apply_patches.py` |
| Codec 2.0 (`mediaswcodec`) | Blank web pages | Disabled; uses OMX (`../modules/ion_pw5` adds `/dev/ion`) |

`InProcessNetworkStack` runs inside `system_server` to save a process.

## Stripped packages

`device/pw5/pw5.mk` lists packages explicitly without inheriting Google's defaults. Dropped: phone, SMS, Bluetooth, NFC, camera, printing, live wallpapers, screensaver, backup, managed profiles, `statsd`, `perfetto`, `incidentd`, `iorapd`, `gpuservice`, `gsid`, `update_engine`, `vold`, `netd`, `wificond`, `healthd`.

Launcher is `Launcher3` built as `Launcher3GoIconRecents` (no search bar, work tab, or feed; uses light Recents). Quickstep window animations are disabled (need GPU render thread). Task snapshots are scaled to 10% (`config_lowRamTaskSnapshotsAndRecents`). `Bitmap.cpp` copies graphic buffers to/from software bitmaps so screenshots work without a GPU.

## Status

| Item | Status |
|---|---|
| Source, product, package list | Done |
| Patches (`apply_patches.py`) | Done |
| CPU renderer | Unit tests pass (44 checks) |
| Boot animation (`device/pw5/bootanim`) | CPU AOSP logo; disable with `ANDROID_BOOTANIM=0` |
| Desktop test window | `ui/window.sh` + `ui/view.c` |
| Real PW5 (`kindle/`, `package.sh`) | Working since 2026-12-28 (boot, touch, Exit, reboot, Wi-Fi, web) |
| Touch chip stuck-finger issue | Workaround in `native/pw5-touch-guard.c` |
| `bpf_pw5` module | 42/42 QEMU checks; untested on hardware, unused by image |
| `ion_pw5` module | 52/52 QEMU checks; untested on hardware, unused by image |

QEMU memory (474 MB): ~214 MB free at home screen, ~193 MB free after Clock, Gallery, Files, Settings, and a web page (real Kindle also runs Kindle OS).

**Known gaps:** YV12 video surfaces, blank area where Settings search bar sits, clock starts at 1970 on first boot.

**TODO:**
1. Port sound from 8.1.
2. Port microG.
3. Optional: Codec 2.0 via `ion_pw5`; route Android BPF calls to `/dev/pw5bpf` with smaller maps.

## Commands

```sh
./fetch_source.sh        # download AOSP
./build.sh nothing       # check config
JOBS=5 ./build.sh        # build
./try.sh 300             # build image, boot headless in QEMU, wait up to 300 s
qemu/shot.sh out.png     # screenshot; qemu/log.sh 'cmd' for root shell
ui/window.sh [fresh]     # interactive QEMU window ("fresh" uses newest image)
cd native/test && g++ -std=c++17 -O2 compose_test.cpp -o /tmp/t && /tmp/t
```

## References

- [Android 10 CDD](https://source.android.com/docs/compatibility/10/android-10-cdd)
- [APEX](https://source.android.com/docs/core/ota/apex)
- [lmkd](https://source.android.com/docs/core/perf/lmkd)
- [eBPF traffic monitor](https://source.android.com/docs/core/data/ebpf-traffic-monitor)
- Low-memory doc (removed from live site; March 2019 revision `02a62fc2` in docs repo)
