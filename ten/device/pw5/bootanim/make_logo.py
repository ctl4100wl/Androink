#!/usr/bin/env python3
"""Turn AOSP's two boot logo pictures into logo.h (run once; logo.h is kept)"""
import zlib, struct, sys, os
D = os.path.join(os.path.dirname(os.path.abspath(__file__)), '../../../src/frameworks/base/core/res/assets/images/')
def png(p, n):
    d = open(D + p, 'rb').read(); i = 8; z = b''
    while i < len(d):
        l, t = struct.unpack('>I4s', d[i:i+8])
        if t == b'IHDR': w, h, b, c = struct.unpack('>IIBB', d[i+8:i+18]); assert b == 8
        if t == b'IDAT': z += d[i+8:i+8+l]
        i += l + 12
    r = zlib.decompress(z); s = w * n; prev = bytearray(s); rows = []
    for y in range(h):
        f = r[y*(s+1)]; x = bytearray(r[y*(s+1)+1:(y+1)*(s+1)])
        for k in range(s):
            a = x[k-n] if k >= n else 0; u = prev[k]; ul = prev[k-n] if k >= n else 0
            if f == 1: x[k] = (x[k] + a) & 255
            elif f == 2: x[k] = (x[k] + u) & 255
            elif f == 3: x[k] = (x[k] + (a + u) // 2) & 255
            elif f == 4:
                q = a + u - ul; e = (abs(q-a), abs(q-u), abs(q-ul))
                x[k] = (x[k] + (a if e[0] <= e[1] and e[0] <= e[2] else u if e[1] <= e[2] else ul)) & 255
        rows.append(x); prev = x
    return w, h, rows
w, h, m = png('android-logo-mask.png', 4); W, H, s = png('android-logo-shine.png', 3)
print(w, h, W, H, 'mask colour', {tuple(r[k*4:k*4+3]) for r in m for k in range(w)}, 'shine differs by row:', max(abs(a-b) for r in s for a, b in zip(r, s[0])))
# where the mask is see-through, the shine shows
cut = [255 - r[k*4+3] for r in m for k in range(w)]
rle = []
for v in cut:
    if rle and rle[-1] == v and rle[-2] < 255: rle[-2] += 1
    else: rle += [1, v]
def arr(n, a): return 'static const unsigned char %s[] = {\n%s\n};\n' % (n, '\n'.join(','.join(map(str, a[i:i+40])) + ',' for i in range(0, len(a), 40)))
open(os.path.join(os.path.dirname(os.path.abspath(__file__)), 'logo.h'), 'w').write(
  '// Made by make_logo.py from AOSP android-logo-mask.png and android-logo-shine.png\nenum { LOGO_W = %d, LOGO_H = %d, SHINE_W = %d };\n' % (w, h, W)
  + arr('kLogoRle', rle) + arr('kShine', [s[H//2][k*3+1] for k in range(W)]))
print(len(rle))
