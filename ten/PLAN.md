# Android 10 on the Paperwhite 5: requirements and plan

Full AOSP 10 (`android-security-10.0.0_r75`), cut down by hand. Not Android Go. The 8.1 port in
`../oreo` is the base for the fixes, the scripts and the test setup, and stays as it is.

## Is it possible?

Yes, but not by Google's rules, and memory is the real limit.

| | Google asks for | Kindle |
|---|---|---|
| Memory, 32-bit, this screen size | 896 MB (CDD 7.6.1); 416 MB only for small qHD screens | 474 MB |
| Graphics | OpenGL ES 1.1 and 2.0 | no GPU: screen drawn by the CPU, SwiftShader for apps |
| Memory pressure (`lmkd`) | PSI, or vmpressure as fallback | neither set up; reads `/proc/meminfo` |
| SELinux, seccomp | required | reported as disabled |
| eBPF | only for devices first sold with Android 9 or later on 4.9+ | optional module `../modules/bpf_pw5` |
| APEX | flattened form allowed on 10 | flattened: plain folders, no loop devices or dm-verity |
| Binder | 64-bit interface for new devices | 32-bit interface, still in the 10 source |

So it can never be certified. I found no published Android 10 build for 512 MB; the closest are
LineageOS 17.1 builds for phones with 1 GB. Expect fewer apps kept open than on 8.1.

## What Android 10 needs to start

"Blocks" means that `system_server` waits forever or crashes without it.

| Needed | Without it | Answer here |
|---|---|---|
| `apexservice` (apexd) | package manager throws | `java/Pw5Stubs.java` |
| `netd`, `dnsresolver` | waits forever | `java/Pw5Stubs.java`; the Kindle keeps its network |
| `vold`, `storaged` | asks again every second, no storage | `java/Pw5Stubs.java`; reports built-in storage only |
| health service | battery service waits forever | battery read from `/sys` |
| suspend service | power manager waits forever | requests ignored; the Kindle decides when to sleep |
| GLES 2 in SurfaceFlinger | aborts | `native/renderengine`: a CPU renderer |
| `installd`, `keystore`, `servicemanager`, `hwservicemanager`, `logd`, `lmkd` | blocks | run, started by the init script |
| `idmap2d` | overlays fail | runs |
| `ashmemd` | shared memory fails | not run; apps open the device directly |
| Installer, PermissionController, ExtServices, ExtShared, WebView | package manager throws, or apps crash | in the image |
| `/apex/*`, bootstrap linker | nothing runs | plain folders, put in place by `build_image.sh` |
| sockets `zygote`, `usap_pool_primary` | zygote stops | `native/pw5-unshare.c` and the init script |
| Hardware bitmaps | launcher crashes from the second start on | `apply_patches.py`: ordinary bitmaps instead |
| Codec 2.0 (`mediaswcodec`) | web pages stay blank | off; the older OMX codecs are used. It needs `/dev/ion`, see `../modules/ion_pw5` |

The network stack runs inside `system_server` (`InProcessNetworkStack`), which saves a process.

## What is left out

No package list of Google's is inherited, because Android 10 cannot remove an inherited package.
`device/pw5/pw5.mk` names everything. Left out: phone, SMS, Bluetooth, NFC, camera, printing, live
wallpaper, screen saver, backup, managed profiles, statsd, perfetto, incidentd, iorapd, gpuservice,
gsid, update engine, vold, netd, wificond, healthd.

The launcher is the stock `Launcher3`, without search bar, work tab and Google page, built as `Launcher3GoIconRecents`:
the normal settings and widgets plus Google's light Recents list (icon, small picture, name, Clear all). The window
animations of Quickstep are off, they need the GPU's render thread; apps open with the system's own transitions.
Task pictures are taken at 10% (`config_lowRamTaskSnapshotsAndRecents`). `Bitmap.cpp` copies graphics buffers to
ordinary bitmaps and back, so anything that wraps a screenshot works without a GPU.

## State

| Step | State |
|---|---|
| Source, product, trimmed package list | done, build system accepts it |
| Launch patches (`apply_patches.py`) | written; see "Compiled" below |
| CPU renderer | pixel code tested on the PC (44 checks) |
| BPF module | 42 of 42 checks in QEMU; not tried on a Kindle |
| Full image, init script for 10, first boot in QEMU | done: home screen, app list, Settings, web pages |
| ION module | 52 of 52 checks in QEMU; not tried on a Kindle, not used by the image yet |
| Clickable window on the PC | `ui/window.sh`; own viewer `ui/view.c`, because QEMU's window took two thirds of the emulated speed |
| Boot animation | `device/pw5/bootanim`: AOSP's "android" logo, drawn by the CPU. `ANDROID_BOOTANIM=0` turns it off |
| Wi-Fi and network shown to apps, microG, input, sound | to do, port from 8.1 |
| Android's BPF calls sent to `/dev/pw5bpf`, smaller maps | to do, optional |
| On the Kindle | to do, only after QEMU |

Memory in QEMU with 474 MB: about 214 MB available at the home screen, about 193 MB after opening Clock,
Gallery, Files, Settings and a web page. These are PC numbers; the Kindle's own programs also need memory.

Known gaps: YV12 video surfaces, an empty area where Settings has its search bar, a clock at 1970 on first start.

On the Kindle since 2026-12-28 (`kindle/`, `package.sh`): start, touch, Exit to Kindle, second start, Wi-Fi
and web pages work. The touch chip once reported a finger that was not there; `native/pw5-touch-guard.c`
resets it.

Next:

1. Sound from 8.1.
2. microG.
3. Optional: Codec 2.0 through the ION module; Android's BPF calls through the BPF module.

## Rules that carry over

zram only, never swap on the eMMC. Never run while USB drive mode is on. Existing installs stay
untouched. Test in QEMU first.

## Commands

    ./fetch_source.sh        # download
    ./build.sh nothing       # check the configuration
    JOBS=5 ./build.sh        # build
    ./try.sh 300             # make the image, boot it hidden in QEMU, wait up to 300 s
    qemu/shot.sh out.png     # its screen;  qemu/log.sh 'command' = root shell in it
    ui/window.sh [fresh]     # boot in a window: mouse = finger. "fresh" takes the newest image
    cd native/test && g++ -std=c++17 -O2 compose_test.cpp -o /tmp/t && /tmp/t

## Sources

* Android 10 Compatibility Definition: https://source.android.com/docs/compatibility/10/android-10-cdd
* APEX: https://source.android.com/docs/core/ota/apex
* lmkd: https://source.android.com/docs/core/perf/lmkd
* eBPF: https://source.android.com/docs/core/data/ebpf-traffic-monitor
* Google's low-memory page is gone; its last text (March 2019) is in the docs repository, revision `02a62fc2`
