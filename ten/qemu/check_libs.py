#!/usr/bin/env python3
"""Every library that a program or library in the image needs must be in the image too"""
import os, subprocess, sys
R = os.path.dirname(os.path.abspath(__file__)) + '/../rootfs'
RE = os.path.dirname(os.path.abspath(__file__)) + '/../../tools/gcc-arm-8.3/bin/arm-linux-gnueabihf-readelf'
have, need = set(), {}
for d, _, fs in os.walk(R):
    for f in fs:
        p = os.path.join(d, f)
        if f.endswith('.so'): have.add(f)
        if os.path.islink(p) or not os.path.isfile(p): continue
        if open(p, 'rb').read(4) != b'\x7fELF' or f.endswith(('.odex', '.oat')): continue
        for l in subprocess.run([RE, '-d', p], capture_output=True, text=True).stdout.splitlines():
            if '(NEEDED)' in l: need.setdefault(l.split('[')[1][:-1], []).append(os.path.relpath(p, R))
bad = {k: v for k, v in need.items() if k not in have}
for k, v in sorted(bad.items()): print(k, '<-', *v[:6])
print('missing:', len(bad)); sys.exit(bool(bad))
