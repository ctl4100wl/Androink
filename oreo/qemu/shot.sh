#!/bin/bash
# shot.sh out.png: what the virtual framebuffer (the Kindle's /dev/fb1) shows now
cd "$(dirname "$0")" || exit 1
Y=$(./guest.py 'cat /sys/class/graphics/fb1/pan /sys/class/graphics/fb0/pan 2>/dev/null; dd if=/dev/graphics/fb0 of=/dev/block/vdb bs=65536 2>/dev/null; sync' | grep -o ',[0-9]*' | head -1 | tr -d ,)
python3 -I - "$1" "${Y:-0}" <<'P'
import sys, zlib, struct
w, h = 1236, 1648; y0 = int(sys.argv[2])
d = open('shot.raw', 'rb').read(w * 4 * (h * 2))[y0 * w * 4:]
rows = b''.join(b'\0' + bytes(b for x in (d[y*w*4:(y+1)*w*4],) for b in memoryview(x)) for y in range(h))
def ch(t, b): return struct.pack('>I', len(b)) + t + b + struct.pack('>I', zlib.crc32(t + b))
# alpha is not meaningful on a framebuffer: force opaque
r = bytearray(rows)
for y in range(h):
    o = y * (w * 4 + 1) + 1; r[o + 3:o + w * 4:4] = b'\xff' * w
open(sys.argv[1], 'wb').write(b'\x89PNG\r\n\x1a\n' + ch(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 6, 0, 0, 0)) + ch(b'IDAT', zlib.compress(bytes(r), 3)) + ch(b'IEND', b''))
P
