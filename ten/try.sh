#!/bin/bash
# Assemble the image, check its libraries and boot it in QEMU. $1 = seconds to wait
cd "$(dirname "$0")" || exit 1
python3 -c "
import socket
s=socket.socket(socket.AF_UNIX); s.connect('qemu/monitor.sock'); s.sendall(b'quit\n'); s.recv(100)" 2>/dev/null; sleep 1
./build_image.sh > image.log 2>&1 || { tail -5 image.log; exit 1; }
python3 qemu/check_libs.py || exit 1
rm -f qemu/console.log
(cd qemu && setsid ./run.sh > run.out 2>&1 &)
qemu/wait_boot.sh "${1:-400}"
