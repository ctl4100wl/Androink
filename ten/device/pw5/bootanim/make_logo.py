#!/usr/bin/env python3
"""Turn ../../../art/logo.png into logo.h for the boot screen: 16 greys, as value and length (run once; logo.h is kept)"""
import zlib, struct, os
D = os.path.dirname(os.path.abspath(__file__))
def png(p, n):
    d = open(p, 'rb').read(); i = 8; z = b''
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
w, h, rows = png(D + '/../../../art/logo.png', 3)
grey = [min(15, (r[k*3] * 299 + r[k*3+1] * 587 + r[k*3+2] * 114 + 8500) // 17000) for r in rows for k in range(w)]
# the green is not even in the picture: make it one grey, or the panel shows its blocks
for i, v in enumerate(grey):
    r, g, b = rows[i // w][i % w * 3 : i % w * 3 + 3]
    if 4 <= v <= 9 and g - max(r, b) > 50: grey[i] = 7
rle = []
for v in grey:
    if rle and rle[-1] == v and rle[-2] < 255: rle[-2] += 1
    else: rle += [1, v]
open(D + '/logo.h', 'w').write('// Made by make_logo.py from art/logo.png\nenum { LOGO_W = %d, LOGO_H = %d };\nstatic const unsigned char kLogoRle[] = {\n%s\n};\n'
    % (w, h, '\n'.join(','.join(map(str, rle[i:i+40])) + ',' for i in range(0, len(rle), 40))))
print(w, h, len(rle))
