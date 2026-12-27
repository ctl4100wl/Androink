#!/usr/bin/env python3
"""Unpack Google's Android 5.1 emulator image into work/stock/system (untouched) and rootfs/
(the copy that gets stripped), and extract the boot classes that the other steps need.

Usage: unpack_stock.py armeabi-v7a-22_r02.zip"""
import gzip, os, shutil, stat, subprocess, sys, zipfile

A = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(A)
JAVA = os.environ.get("JAVA", "java")
WORK, ROOTFS = f"{A}/work", f"{A}/rootfs"


def cpio(data, out):
    """newc archive, as used by ramdisk.img (only files, folders and links matter here)"""
    p = 0
    while True:
        assert data[p:p + 6] == b"070701", "not a newc cpio"
        f = [int(data[p + 6 + i * 8:p + 14 + i * 8], 16) for i in range(13)]
        mode, size, nlen = f[1], f[6], f[11]
        name = data[p + 110:p + 109 + nlen].decode()
        p = (p + 110 + nlen + 3) & ~3
        body = data[p:p + size]
        p = (p + size + 3) & ~3
        if name == "TRAILER!!!":
            return
        assert not name.startswith("/") and ".." not in name.split("/"), name
        dst = os.path.join(out, name)
        if stat.S_ISDIR(mode):
            os.makedirs(dst, exist_ok=True)
        elif stat.S_ISLNK(mode):
            os.symlink(body.decode(), dst)
        elif stat.S_ISREG(mode):
            with open(dst, "wb") as o:
                o.write(body)
            os.chmod(dst, stat.S_IMODE(mode))


def main():
    for d in (WORK, ROOTFS):
        shutil.rmtree(d, ignore_errors=True)
    os.makedirs(f"{WORK}/stock")
    os.makedirs(f"{WORK}/oat2dex")
    os.makedirs(ROOTFS)
    with zipfile.ZipFile(sys.argv[1]) as z:
        for n in ("system.img", "ramdisk.img"):
            with z.open(f"armeabi-v7a/{n}") as i, open(f"{WORK}/{n}", "wb") as o:
                shutil.copyfileobj(i, o, 1 << 20)
    cpio(gzip.open(f"{WORK}/ramdisk.img").read(), ROOTFS)
    # debugfs cannot set ownership as a normal user and says so for every file; build_image.sh sets it
    os.makedirs(f"{WORK}/stock/system")
    subprocess.run(["debugfs", "-R", f'rdump / "{WORK}/stock/system"', f"{WORK}/system.img"],
                   check=True, stderr=subprocess.DEVNULL)
    shutil.rmtree(f"{WORK}/stock/system/lost+found", ignore_errors=True)
    assert os.path.exists(f"{WORK}/stock/system/build.prop"), "could not read system.img"
    shutil.rmtree(f"{ROOTFS}/system", ignore_errors=True)
    shutil.copytree(f"{WORK}/stock/system", f"{ROOTFS}/system", symlinks=True)
    os.unlink(f"{WORK}/system.img")

    shutil.copy(f"{WORK}/stock/system/framework/arm/boot.oat", f"{WORK}/oat2dex/")
    subprocess.run([JAVA, "-jar", f"{ROOT}/tools/oat2dex.jar", "boot", f"{WORK}/oat2dex/boot.oat"], check=True)


main()
