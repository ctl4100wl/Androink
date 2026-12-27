#!/usr/bin/env python3
"""Small fixes the chroot needs on top of strip_aosp.py."""
import hashlib, os, shutil

A = os.path.dirname(os.path.abspath(__file__))
ROOTFS = f"{A}/rootfs"
LIB = f"{ROOTFS}/system/lib"

# The Kindle kernel has no SELinux: make the two service-manager checks in libselinux succeed
# (Thumb "movs r0, #0; bx lr").
OFFSETS = (0x3e28, 0x409c)
STOCK_SHA = "2ccf706c4c52770d112728555e14a78b714046c9a0e4cf312d30c8fd52254e27"
data = bytearray(open(f"{LIB}/libselinux.so", "rb").read())
assert hashlib.sha256(data).hexdigest() == STOCK_SHA, "unexpected libselinux.so"
for o in OFFSETS:
    data[o:o + 4] = bytes.fromhex("00207047")
open(f"{LIB}/libselinux.so", "wb").write(data)

# Emulator-only graphics drivers: they need a host GPU. gralloc.default and libGLES_android remain.
for f in ("egl/libEGL_emulation.so", "egl/libGLESv1_CM_emulation.so", "egl/libGLESv2_emulation.so",
          "hw/gralloc.goldfish.so", "hw/gralloc.ranchu.so"):
    os.unlink(f"{LIB}/{f}")

shutil.copy(f"{A}/default.prop", f"{ROOTFS}/default.prop")
os.chmod(f"{ROOTFS}/default.prop", 0o644)

# Android's init normally makes this link; without it no media codecs are found.
if os.path.isdir(f"{ROOTFS}/etc") and not os.path.islink(f"{ROOTFS}/etc"):
    os.rmdir(f"{ROOTFS}/etc")
if not os.path.islink(f"{ROOTFS}/etc"):
    os.symlink("/system/etc", f"{ROOTFS}/etc")
