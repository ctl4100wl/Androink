#!/usr/bin/env python3
"""Deodex all kept system APKs (including Launcher2, SystemUI, Settings,
PackageInstaller) so Android 5.1 ART can load/compile them after removing
boot.oat/boot.art."""

import os
import shutil
import subprocess
import zipfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
JAVA = os.environ.get("JAVA", "java")
OAT2DEX = os.path.join(ROOT, "tools/oat2dex.jar")
BOOT_DEX = os.path.join(ROOT, "aosp/work/oat2dex/boot.oat-dex")
SYS = os.path.join(ROOT, "aosp/rootfs/system")


def inject_dex(apk_path, dex_files):
    tmp = apk_path + ".tmp"
    with zipfile.ZipFile(apk_path, "r") as zin, zipfile.ZipFile(tmp, "w") as zout:
        existing = set()
        for item in zin.infolist():
            if item.filename in dex_files:
                continue
            existing.add(item.filename)
            zout.writestr(item, zin.read(item.filename))
        for arcname, src in dex_files.items():
            zout.write(src, arcname=arcname, compress_type=zipfile.ZIP_DEFLATED)
    os.replace(tmp, apk_path)


def main():
    deodexed = 0
    for sub in ["app", "priv-app"]:
        base = os.path.join(SYS, sub)
        for app in sorted(os.listdir(base)):
            app_dir = os.path.join(base, app)
            if not os.path.isdir(app_dir):
                continue
            apk = os.path.join(app_dir, f"{app}.apk")
            odex = os.path.join(app_dir, "arm", f"{app}.odex")
            if not os.path.isfile(apk) or not os.path.isfile(odex):
                continue

            with zipfile.ZipFile(apk, "r") as z:
                if "classes.dex" in z.namelist():
                    print(f"SKIP {sub}/{app}: already has classes.dex")
                    continue

            dex_out_dir = os.path.join(app_dir, "arm", f"{app}.odex-dex")
            if os.path.exists(dex_out_dir):
                shutil.rmtree(dex_out_dir)

            res = subprocess.run(
                [JAVA, "-jar", OAT2DEX, odex, BOOT_DEX],
                capture_output=True,
                text=True,
            )
            if res.returncode != 0 and not os.path.isdir(dex_out_dir):
                print(res.stdout)
                print(res.stderr)
                raise RuntimeError(f"oat2dex failed for {sub}/{app}")

            dex_map = {}
            main_dex = os.path.join(dex_out_dir, f"{app}.dex")
            if not os.path.isfile(main_dex):
                # Fallback: pick first non-classes2 .dex
                cands = sorted(f for f in os.listdir(dex_out_dir) if f.endswith(".dex"))
                if not cands:
                    raise RuntimeError(f"No dex output found for {sub}/{app}")
                main_dex = os.path.join(dex_out_dir, cands[0])
            dex_map["classes.dex"] = main_dex

            for fn in sorted(os.listdir(dex_out_dir)):
                if "classes" in fn and fn.endswith(".dex"):
                    # e.g. App-classes2.dex -> classes2.dex
                    arc = fn.split("-", 1)[1] if "-" in fn else fn
                    dex_map[arc] = os.path.join(dex_out_dir, fn)

            inject_dex(apk, dex_map)
            shutil.rmtree(os.path.join(app_dir, "arm"))
            deodexed += 1
            print(f"OK {sub}/{app}: injected {sorted(dex_map.keys())}")

    print(f"\nDeodexed {deodexed} APKs. Final verification:")
    missing = 0
    for sub in ["app", "priv-app"]:
        base = os.path.join(SYS, sub)
        for app in sorted(os.listdir(base)):
            app_dir = os.path.join(base, app)
            apk = os.path.join(app_dir, f"{app}.apk")
            odex = os.path.join(app_dir, "arm", f"{app}.odex")
            if os.path.isfile(apk):
                with zipfile.ZipFile(apk) as z:
                    has_dex = "classes.dex" in z.namelist()
                has_odex = os.path.isfile(odex)
                if not has_dex or has_odex:
                    missing += 1
                print(f"  {sub}/{app}: has_dex={has_dex} has_odex={has_odex}")
    if missing:
        raise RuntimeError(f"{missing} APKs still missing classes.dex or have stale odex!")


if __name__ == "__main__":
    main()
