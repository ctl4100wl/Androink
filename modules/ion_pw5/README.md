<p align="center"><img src="https://raw.githubusercontent.com/ctl4100wl/androink/main/docs/banner.png" alt="Androink" width="700"></p>

# ion_pw5.ko

Out-of-tree build of generic ION from Amazon's 5.18.1 kernel source (`4.9.77-lab126`, `drivers/staging/android/ion`) exposing `/dev/ion` with a single system-page heap. The Kindle kernel disables ION but exports the required symbols.

Changes from source:
- Dropped MediaTek heap and tracepoints.
- Replaced `zap_page_range` → `zap_vma_ptes`, `dentry_path` → `dentry_path_raw`, and added a local `plist_add` (originals aren't exported).
- Removed the 8 MB reserved pool (`main.c` replaces `ion_dummy_driver.c`). Heaps needing boot-reserved memory aren't available.
- Module cannot be unloaded.

Build & test:
- `make` or `../build_modules.sh` → `dist/ion_pw5.ko`
- `test/run_qemu.sh` (52/52 checks pass in QEMU; untested on hardware)
