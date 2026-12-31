<p align="center"><img src="https://raw.githubusercontent.com/ctl4100wl/androink/main/docs/banner.png" alt="Androink" width="700"></p>

# bpf_pw5.ko

Out-of-tree eBPF module for the Paperwhite 5 kernel (`4.9.77-lab126`), built from Amazon's 5.18.1 GPL source like `ashmem_pw5`. The stock kernel includes the BPF interpreter but omits the `bpf()` syscall, maps, verifier, and cgroup hooks used by Android 10 for per-app traffic accounting.

**Status:** 42/42 checks pass in QEMU; not yet loaded on a real Kindle. Unused by default — Android 10 falls back to `qtaguid`.

## Features

- `/dev/pw5bpf`: `PW5_BPF_CALL` ioctl wraps the three `bpf(2)` arguments and return value (see `bpf_pw5.h`). Patching `libbpf_android` / `libbpf` to call it is still TODO.
- `bpf` filesystem for pinned maps and programs.
- Hash and array maps (plus per-CPU variants); socket filter and cgroup skb programs.
- `BPF_CGROUP_INET_INGRESS/EGRESS` runs device-wide via netfilter (cgroup ID is ignored).
- Count-only by default; dropping packets requires `echo 1 > /sys/module/bpf_pw5/parameters/enforce`.
- Loading programs, creating maps, and attaching require root; non-root callers can access map entries they hold.

## Limitations

- No perf events, prog/cgroup arrays, tail calls, JIT, or `cgroupsock/inet/create` (not in 4.9; Android 10 ignores its absence).
- `clatd.o` is untested.
- Default Android map sizes take ~5 MB of kernel RAM — shrink them in `bpf_shared.h` first.

## Build & test

```sh
make               # requires ../../kernel prepared (see ../build_modules.sh)
test/run_qemu.sh   # runs test/bpftest.c in QEMU with Android 10's netd.o
```
