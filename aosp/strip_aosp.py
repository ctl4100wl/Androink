#!/usr/bin/env python3
"""Strip AOSP 5.1 (API 22) rootfs in Chinese-smartwatch style while keeping
full APK install/run support (PackageInstaller, DefaultContainerService,
SettingsProvider, Settings, SystemUI, Launcher2, DownloadProvider,
MediaProvider, ExternalStorageProvider, InputDevices, KeyChain,
CertInstaller, webview, Shell)."""

import os
import shutil
import sys

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "rootfs")
SYS = os.path.join(ROOT, "system")

REMOVE_APPS = [
    "BasicDreams",
    "Browser",
    "Calculator",
    "Calendar",
    "CaptivePortalLogin",
    "CustomLocale",
    "DeskClock",
    "Development",
    "DevelopmentSettings",
    "DocumentsUI",
    "Email",
    "EmulatorSmokeTests",
    "Exchange2",
    "Fallback",
    "Gallery",
    "Gallery2",
    "Galaxy4",
    "HoloSpiralWallpaper",
    "LegacyCamera",
    "Camera2",
    "LiveWallpapers",
    "LiveWallpapersPicker",
    "Music",
    "MusicFX",
    "NetSpeed",
    "NoiseField",
    "OpenWnn",
    "PacProcessor",
    "PhaseBeam",
    "PicoTts",
    "PrintSpooler",
    "Protips",
    "QuickSearchBox",
    "SdkSetup",
    "SoundRecorder",
    "SpeechRecorder",
    "VisualizationWallpapers",
    "WallpaperCropper",
    "NfcNci",
    "Bluetooth",
]

REMOVE_PRIV_APPS = [
    "BackupRestoreConfirmation",
    "CalendarProvider",
    "CellBroadcastReceiver",
    "Contacts",
    "ContactsProvider",
    "Dialer",
    "FusedLocation",
    "ManagedProvisioning",
    "Mms",
    "MmsService",
    "OneTimeInitializer",
    "Provision",
    "SharedStorageBackup",
    "Telecom",
    "TeleService",
    "TelephonyProvider",
    "VpnDialogs",
]

KEEP_FONTS = {
    "Roboto-Regular.ttf",
    "Roboto-Bold.ttf",
    "DroidSansMono.ttf",
    "DroidSansFallback.ttf",
    "DroidSans.ttf",
    "DroidSans-Bold.ttf",
    "Clockopia.ttf",
}

def dir_size(path):
    total = 0
    if not os.path.exists(path):
        return 0
    for r, _, files in os.walk(path):
        for f in files:
            p = os.path.join(r, f)
            if not os.path.islink(p):
                total += os.path.getsize(p)
    return total

def rm_path(p):
    if os.path.islink(p) or os.path.isfile(p):
        sz = os.path.getsize(p) if not os.path.islink(p) else 0
        os.unlink(p)
        return sz
    if os.path.isdir(p):
        sz = dir_size(p)
        shutil.rmtree(p)
        return sz
    return 0

def main():
    before = dir_size(SYS)
    saved = 0

    for name in REMOVE_APPS:
        p = os.path.join(SYS, "app", name)
        if os.path.exists(p):
            s = rm_path(p)
            saved += s
            print(f"  removed /system/app/{name} ({s/1024:.0f} KB)")

    for name in REMOVE_PRIV_APPS:
        p = os.path.join(SYS, "priv-app", name)
        if os.path.exists(p):
            s = rm_path(p)
            saved += s
            print(f"  removed /system/priv-app/{name} ({s/1024:.0f} KB)")

    # Remove media audio, bootanimation, tts, srec
    for rel in ["media/audio", "media/bootanimation.zip", "tts", "usr/srec"]:
        p = os.path.join(SYS, rel)
        if os.path.exists(p):
            s = rm_path(p)
            saved += s
            print(f"  removed /system/{rel} ({s/1024:.0f} KB)")

    # Keep only essential fonts + 1 fallback
    fonts_dir = os.path.join(SYS, "fonts")
    if os.path.isdir(fonts_dir):
        font_saved = 0
        for fn in sorted(os.listdir(fonts_dir)):
            if fn not in KEEP_FONTS:
                font_saved += rm_path(os.path.join(fonts_dir, fn))
        saved += font_saved
        print(f"  stripped redundant fonts ({font_saved/1024:.0f} KB), kept: {sorted(os.listdir(fonts_dir))}")

    # Remove unnecessary emulator/debug binaries in xbin if huge
    for extra in ["xbin/tcpdump", "xbin/strace", "xbin/netperf", "xbin/netserver"]:
        p = os.path.join(SYS, extra)
        if os.path.exists(p):
            saved += rm_path(p)

    # Force software GLES via egl.cfg
    egl_dir = os.path.join(SYS, "lib", "egl")
    os.makedirs(egl_dir, exist_ok=True)
    egl_cfg = os.path.join(egl_dir, "egl.cfg")
    with open(egl_cfg, "w") as f:
        f.write("0 0 android\n")
    print(f"  wrote {egl_cfg}: '0 0 android'")

    # Tune /system/build.prop for low-RAM Kindle PW5
    bp = os.path.join(SYS, "build.prop")
    orig = open(bp).read()
    marker = "# --- Kindle PW5 low-RAM smartwatch tuning ---"
    if marker in orig:
        orig = orig[:orig.index(marker)].rstrip() + "\n"
    tuning = f"""
{marker}
ro.config.low_ram=true
dalvik.vm.heapstartsize=4m
dalvik.vm.heapgrowthlimit=48m
dalvik.vm.heapsize=96m
dalvik.vm.dex2oat-filter=interpret-only
dalvik.vm.image-dex2oat-filter=interpret-only
dalvik.vm.dex2oat-threads=1
dalvik.vm.dex2oat-Xmx=64m
ro.sf.lcd_density=240
sys.sysctl.extra_free_kbytes=4096
ro.adb.secure=0
persist.service.adb.enable=1
service.adb.tcp.port=5555
ro.kernel.qemu=0
debug.hwui.renderer=skiagl
persist.sys.ui.hw=false
ro.surface_flinger.has_HDR_display=false
config.disable_bluetooth=true
config.disable_telephony=true
config.disable_location=true
config.disable_media=false
config.disable_atlas=true
"""
    with open(bp, "w") as f:
        f.write(orig + tuning)
    print("  updated /system/build.prop with low-RAM tuning")

    # Create standard Android top-level mountpoints
    for d in ["data", "cache", "proc", "sys", "dev", "mnt/sdcard", "storage", "acct", "config", "etc"]:
        os.makedirs(os.path.join(ROOT, d), exist_ok=True)
    # Remove unused userdata/etc symlinks? Keep standard layout cleanly.

    after = dir_size(SYS)
    print(f"\n/system size before: {before/(1024*1024):.1f} MB")
    print(f"/system size after:  {after/(1024*1024):.1f} MB")
    print(f"Total stripped:      {(before - after)/(1024*1024):.1f} MB")

if __name__ == "__main__":
    main()
