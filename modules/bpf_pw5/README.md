<p align="center"><img src="https://raw.githubusercontent.com/ctl4100wl/androink/main/docs/banner.png" alt="Androink" width="700"></p>

# bpf_pw5.ko: eBPF for the Kindle's own kernel

The Paperwhite 5 kernel (4.9.77-lab126) contains the BPF interpreter but not the `bpf()` system call,
the maps, the verifier or the cgroup hooks. Android 10 uses them to count traffic per app. This module
adds them without replacing the kernel. It is built from the 5.18.1 GPL source, like `ashmem_pw5`.

**State:** passes 42 of 42 checks in QEMU on the Kindle's kernel source. It has not been loaded on a
real Kindle yet. Android 10 does not need it to start: without it, Android uses the older qtaguid
counters, which this kernel has.

## What it offers

* `/dev/pw5bpf`: one ioctl, `PW5_BPF_CALL`, takes the three arguments of `bpf(2)` and returns what
  `bpf(2)` would (see `bpf_pw5.h`). A module cannot add a system call, so the callers in Android
  (`libbpf_android`, `libbpf`) must be pointed at it. That patch is not written yet.
* The `bpf` file system for pinned maps and programs.
* Hash and array maps, each also in a per-CPU form; socket filter and cgroup skb programs.
* `BPF_CGROUP_INET_INGRESS/EGRESS`: attached programs run for the whole device through netfilter.
  The cgroup in the request is ignored.

## Safety

* Attached programs only count. They can drop packets only after
  `echo 1 > /sys/module/bpf_pw5/parameters/enforce`, so a wrong rule cannot cut off the Kindle's Wi-Fi.
* Loading programs, creating maps and attaching need root. Other users can read and write entries of
  maps they were given.

## Not there

Perf events, program and cgroup arrays, tail calls, a JIT, and `cgroupsock/inet/create` (the type
does not exist in 4.9; Android 10 uses it for the INTERNET permission and accepts its absence).
`clatd.o` has not been tried. Android's default map sizes can take up to about 5 MB of kernel memory,
so make them smaller in `bpf_shared.h` first.

## Build and test

    make                    # needs ../../kernel prepared, see ../build_modules.sh
    test/run_qemu.sh        # runs test/bpftest.c in QEMU, with Android 10's own netd.o
