# Kindle Paperwhite 5: MT8110, two Cortex-A53 cores running a 32-bit 4.9 kernel, no GPU
TARGET_NO_BOOTLOADER := true
TARGET_NO_KERNEL := true
TARGET_NO_RECOVERY := true
TARGET_ARCH := arm
# Android 10 only accepts cortex-a53 together with armv8-a. cortex-a7 is the same kind of in-order core,
# and its code also runs on QEMU's ARMv7 machine, where every build is tested first.
TARGET_ARCH_VARIANT := armv7-a-neon
TARGET_CPU_VARIANT := cortex-a7
TARGET_CPU_ABI := armeabi-v7a
TARGET_CPU_ABI2 := armeabi

# The Paperwhite 5's kernel has the old 32-bit binder (protocol 7). TARGET_USES_64_BIT_BINDER must stay
# unset for it, and so must PRODUCT_SHIPPING_API_LEVEL, which forces the 64-bit one and Treble.
# The Paperwhite 6 (kernel 5.15) only has protocol 8: build with KINDLE=pw6.
ifeq ($(KINDLE),pw6)
TARGET_USES_64_BIT_BINDER := true
endif

# No loop devices or dm-verity in the chroot: APEX modules are plain folders
TARGET_FLATTEN_APEX := true

USE_OPENGL_RENDERER := true
NUM_FRAMEBUFFER_SURFACE_BUFFERS := 2
USE_CAMERA_STUB := true
BOARD_USES_GENERIC_AUDIO := false
BOARD_HAVE_BLUETOOTH := false
USE_XML_AUDIO_POLICY_CONF := 1

WITH_DEXPREOPT := true
WITH_DEXPREOPT_BOOT_IMG_AND_SYSTEM_SERVER_ONLY := false

TARGET_USERIMAGES_USE_EXT4 := true
BOARD_SYSTEMIMAGE_PARTITION_SIZE := 1610612736
BOARD_FLASH_BLOCK_SIZE := 512
TARGET_USERIMAGES_SPARSE_EXT_DISABLED := true
