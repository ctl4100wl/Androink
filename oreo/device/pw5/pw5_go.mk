# Android 8.1 Go for the Kindle Paperwhite 5 chroot
$(call inherit-product, $(SRC_TARGET_DIR)/product/go_defaults_512.mk)
$(call inherit-product, $(SRC_TARGET_DIR)/product/core_minimal.mk)

# core_minimal has no fonts, and Android does not start without them
$(call inherit-product, frameworks/base/data/fonts/fonts.mk)
$(call inherit-product, external/roboto-fonts/fonts.mk)
$(call inherit-product, external/noto-fonts/fonts.mk)
$(call inherit-product-if-exists, external/google-fonts/dancing-script/fonts.mk)
$(call inherit-product-if-exists, external/google-fonts/carrois-gothic-sc/fonts.mk)
$(call inherit-product-if-exists, external/google-fonts/coming-soon/fonts.mk)
$(call inherit-product-if-exists, external/google-fonts/cutive-mono/fonts.mk)
$(call inherit-product-if-exists, external/hyphenation-patterns/patterns.mk)
$(call inherit-product-if-exists, frameworks/base/data/keyboards/keyboards.mk)

PRODUCT_NAME := pw5_go
PRODUCT_DEVICE := pw5
PRODUCT_BRAND := Android
PRODUCT_MODEL := Kindle Paperwhite 5
PRODUCT_MANUFACTURER := Amazon
PRODUCT_LOCALES := en_US
PRODUCT_CHARACTERISTICS := tablet
PRODUCT_AAPT_CONFIG := normal large hdpi
PRODUCT_AAPT_PREF_CONFIG := hdpi
DEVICE_PACKAGE_OVERLAYS := device/pw5/overlay

# Apps
PRODUCT_PACKAGES += \
    Browser2 \
    CalendarProvider \
    CaptivePortalLogin \
    CertInstaller \
    ContactsProvider \
    DefaultContainerService \
    DeskClock \
    DocumentsUI \
    ExactCalculator \
    ExternalStorageProvider \
    FusedLocation \
    Gallery2 \
    InputDevices \
    KeyChain \
    LatinIME \
    Launcher3Go \
    Music \
    Provision \
    Settings \
    SystemUI \
    UserDictionaryProvider \
    WallpaperCropper

# Graphics: a light renderer for the screen, SwiftShader for apps that need GLES 2/3
PRODUCT_PACKAGES += \
    libGLES_android \
    libEGL_swiftshader \
    libGLESv1_CM_swiftshader \
    libGLESv2_swiftshader \
    android.hardware.graphics.allocator@2.0-impl \
    android.hardware.graphics.mapper@2.0-impl

# RenderScript on the CPU (blurs and image filters in apps)
PRODUCT_PACKAGES += libRS librs_jni libRS_internal libRSDriver libRSCpuRef libRSCacheDir libbcc bcc ld.mc \
    libclcore.bc libclcore_debug.bc libclcore_neon.bc

# Sound goes nowhere, but players keep running
PRODUCT_PACKAGES += audio.primary.default
PRODUCT_COPY_FILES += \
    device/pw5/audio_policy.conf:system/etc/audio_policy.conf \
    frameworks/av/media/libeffects/data/audio_effects.conf:system/etc/audio_effects.conf \
    frameworks/av/media/libstagefright/data/media_codecs_google_audio.xml:system/etc/media_codecs_google_audio.xml \
    frameworks/av/media/libstagefright/data/media_codecs_google_video_le.xml:system/etc/media_codecs_google_video_le.xml \
    device/pw5/media_codecs.xml:system/etc/media_codecs.xml

PRODUCT_PACKAGES += \
    android.hardware.keymaster@3.0-impl \
    libstagefright_soft_aacdec \
    libstagefright_soft_amrdec \
    libstagefright_soft_avcdec \
    libstagefright_soft_flacdec \
    libstagefright_soft_g711dec \
    libstagefright_soft_gsmdec \
    libstagefright_soft_hevcdec \
    libstagefright_soft_mp3dec \
    libstagefright_soft_mpeg4dec \
    libstagefright_soft_opusdec \
    libstagefright_soft_rawdec \
    libstagefright_soft_vorbisdec \
    libstagefright_soft_vpxdec

PRODUCT_COPY_FILES += device/pw5/pw5_hardware.xml:system/etc/permissions/pw5_hardware.xml

# microG in place of Google Play services (see get_apps.py)
PRODUCT_PACKAGES += GmsCore microGCompanion GsfProxy

# Go leaves most code interpreted to save storage. There is room here, and the CPU is slow:
# compile everything the user opens, and the system server.
PRODUCT_DEXPREOPT_SPEED_APPS += SystemUI Launcher3Go LatinIME Settings SettingsProvider DeskClock \
    ExactCalculator Gallery2 Music Browser2 DocumentsUI MediaProvider ExternalStorageProvider \
    PackageInstaller webview
PRODUCT_SYSTEM_SERVER_COMPILER_FILTER := speed

PRODUCT_PROPERTY_OVERRIDES += \
    ro.sf.lcd_density=240 \
    ro.lmk.critical=100 \
    ro.opengles.version=196608 \
    ro.zygote.disable_gl_preload=1 \
    ro.config.max_starting_bg=2 \
    qemu.hw.mainkeys=0 \
    persist.sys.pw5.swiftshader=1 \
    persist.sys.timezone=UTC \
    debug.sf.nobootanimation=1 \
    dalvik.vm.heapstartsize=8m \
    dalvik.vm.heaptargetutilization=0.75 \
    dalvik.vm.heapminfree=512k \
    dalvik.vm.heapmaxfree=8m \
    dalvik.vm.dex2oat-threads=2 \
    pm.dexopt.install=quicken
