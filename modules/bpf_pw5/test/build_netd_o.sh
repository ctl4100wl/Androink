#!/bin/bash
# Android 10's own traffic program, compiled with the flags of build/soong/bpf/bpf.go
cd "$(dirname "$0")/../../../ten/src" || exit 1
C=$(ls -d prebuilts/clang/host/linux-x86/clang-r353983c*/bin/clang.real 2>/dev/null | head -1); [ -n "$C" ] || C=$(ls -d prebuilts/clang/host/linux-x86/clang-r3*/bin/clang.real | tail -1)
$C --target=bpf -c -nostdlibinc -O2 -isystem bionic/libc/include -isystem bionic/libc/kernel/uapi \
  -isystem bionic/libc/kernel/uapi/asm-arm64 -isystem bionic/libc/kernel/android/uapi -I system/bpf/progs/include \
  -I system/netd/bpf_progs -I system/netd/libnetdbpf/include -I system/netd/libnetdutils/include -Wall -Werror \
  -o "$OLDPWD/netd.o" system/netd/bpf_progs/netd.c && echo "netd.o built with $C"
