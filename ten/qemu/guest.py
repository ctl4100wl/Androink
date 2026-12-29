#!/usr/bin/env python3
"""guest.py [-t seconds] "command": run a root shell command inside the emulated chroot"""
import os, socket, sys, time
a = sys.argv[1:]; limit = 60
if a[0] == '-t': limit = int(a[1]); a = a[2:]
os.chdir(os.path.dirname(os.path.abspath(__file__)))
s = socket.socket(socket.AF_UNIX); s.connect('shell.sock'); s.settimeout(1)
tag = 'END%d' % os.getpid()
s.sendall(('\n{ %s\n} 2>&1; echo %s"_"$?\n' % (a[0], tag)).encode())
out = b''; end = time.time() + limit
while time.time() < end:
    try: out += s.recv(65536)
    except socket.timeout: continue
    if (tag + '_').encode() in out: break
else: out += b'\n[guest.py: timed out]\n'
sys.stdout.write(out.decode('utf8', 'replace').split(tag + '_')[0].replace('\r', ''))
