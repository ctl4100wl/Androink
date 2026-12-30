<p align="center"><img src="https://raw.githubusercontent.com/ctl4100wl/androink/main/docs/banner.png" alt="Androink" width="700"></p>

# ion_pw5: /dev/ion for the Kindle Paperwhite 5

The generic ION code of Amazon's 5.18.1 kernel source (4.9.77-lab126, `drivers/staging/android/ion`), built
off-tree. One heap: ordinary memory pages. The Kindle's kernel has ION switched off, but it exports what ION needs.

Changes against the source: MediaTek's own heap and trace points left out; `zap_page_range` -> `zap_vma_ptes`,
`dentry_path` -> `dentry_path_raw` and a private copy of `plist_add`, because modules can't call the originals;
no 8 MB of set-aside memory (`main.c` replaces `ion_dummy_driver.c`). Heaps that need memory reserved at boot
are not available. The module cannot be unloaded.

- Build: `make`, or `../build_modules.sh` (-> `dist/ion_pw5.ko`)
- Test: `test/run_qemu.sh` (52 checks, all pass in QEMU; not loaded on a Kindle yet)
