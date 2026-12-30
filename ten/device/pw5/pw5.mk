# Android 10 for the Kindle Paperwhite 5 chroot: full AOSP, cut down by hand (not Go).
# Nothing is inherited from the stock product lists, because Android 10 cannot remove a package
# that an inherited list adds. The settings below come from base_system.mk and media_system.mk.

$(call inherit-product, $(SRC_TARGET_DIR)/product/runtime_libart.mk)
$(call inherit-product, frameworks/base/data/fonts/fonts.mk)
$(call inherit-product, external/roboto-fonts/fonts.mk)
$(call inherit-product, external/noto-fonts/fonts.mk)
$(call inherit-product, external/hyphenation-patterns/patterns.mk)
$(call inherit-product, frameworks/base/data/keyboards/keyboards.mk)

PRODUCT_NAME := pw5
PRODUCT_DEVICE := pw5
PRODUCT_BRAND := Android
PRODUCT_MODEL := Kindle Paperwhite 5
ifeq ($(KINDLE),pw6)
PRODUCT_MODEL := Kindle Paperwhite 6
endif
PRODUCT_MANUFACTURER := Amazon
PRODUCT_LOCALES := en_US
PRODUCT_CHARACTERISTICS := tablet
PRODUCT_AAPT_CONFIG := normal large hdpi
PRODUCT_AAPT_PREF_CONFIG := hdpi
DEVICE_PACKAGE_OVERLAYS := device/pw5/overlay
DEVICE_MANIFEST_FILE := device/pw5/manifest.xml

# --- Java framework ---
PRODUCT_BOOT_JARS := $(TARGET_CORE_JARS) framework ext telephony-common voip-common ims-common \
    updatable-media android.test.base
PRODUCT_UPDATABLE_BOOT_MODULES := conscrypt updatable-media
PRODUCT_UPDATABLE_BOOT_LOCATIONS := \
    /apex/com.android.conscrypt/javalib/conscrypt.jar \
    /apex/com.android.media/javalib/updatable-media.jar
PRODUCT_SYSTEM_SERVER_JARS := services wifi-service com.android.location.provider
PRODUCT_SYSTEM_SERVER_APPS := SettingsProvider FusedLocation InputDevices KeyChain

PRODUCT_PACKAGES += \
    framework framework-res framework-sysconfig.xml services wifi-service \
    telephony-common voip-common ims-common javax.obex org.apache.http.legacy \
    android.test.base android.test.mock android.test.runner \
    android.hidl.base-V1.0-java android.hidl.manager-V1.0-java \
    com.android.location.provider com.android.media.remotedisplay com.android.media.remotedisplay.xml \
    platform.xml privapp-permissions-platform.xml

# --- APEX modules, kept as plain folders ---
PRODUCT_PACKAGES += com.android.conscrypt com.android.media com.android.media.swcodec com.android.resolv \
    com.android.tzdata

# --- Native programs that Android needs to start ---
PRODUCT_PACKAGES += \
    app_process cmd crash_dump debuggerd hwservicemanager idmap2 idmap2d init.environ.rc \
    init_system installd keystore ld.config.txt linker lmkd logcat logd servicemanager service surfaceflinger \
    tombstoned tzdatacheck gatekeeperd audioserver mediaserver mediaextractor sensorservice \
    android.hidl.allocator@1.0-service android.hidl.memory@1.0-impl android.hidl.memory@1.0-impl.vendor \
    android.hardware.media.omx@1.0-service mediacodec.policy cgroups.json task_profiles.json \
    libc.bootstrap libdl.bootstrap libm.bootstrap \
    selinux_policy_system selinux_policy_nonsystem shell_and_utilities_system shell_and_utilities_vendor \
    system_manifest.xml system_compatibility_matrix.xml device_compatibility_matrix.xml passwd group \
    vndk_snapshot_package

# --- Command-line tools ---
PRODUCT_PACKAGES += adbd am appops appwidget bugreport content dumpstate dumpsys dpm ime input ip iptables \
    ip6tables locksettings lshal media monkey ndc ping pm run-as screencap pw5-sdcard settings sm svc uiautomator wm \
    device_config
PRODUCT_PACKAGES_DEBUG := procrank showmap sqlite3 strace su

# --- Libraries that are only opened at run time ---
PRODUCT_PACKAGES += \
    libaaudio libamidi libandroid libandroid_runtime libandroid_servers libartpalette-system \
    libaudioeffect_jni libbinder_ndk libcamera2ndk libdrmframework libdrmframework_jni libEGL libETC1 libFFTEm \
    libfilterfw libfilterpack_imageproc libGLESv1_CM libGLESv2 libGLESv3 libjnigraphics libjpeg libmedia_jni \
    libmediandk libmtp libnetd_client libneuralnetworks libOpenMAXAL libOpenSLES libpdfium libpower \
    librtp_jni libsfplugin_ccodec libsoundpool libsqlite libstagefright_omx libsurfaceflinger libusbhost \
    libvulkan libwebviewchromium_loader libwebviewchromium_plat_support libwifi-service libwilhelm \
    libbundlewrapper libdownmix libdynproc libeffectproxy libeffects libldnhncr libreverbwrapper libvisualizer

# --- Packages the system refuses to start without ---
PRODUCT_PACKAGES += \
    PackageInstaller PermissionController ExtServices ExtShared SettingsProvider Shell webview \
    InProcessNetworkStack PlatformCaptivePortalLogin

# --- Apps and the providers behind them ---
PRODUCT_PACKAGES += \
    Launcher3GoIconRecents SystemUI Settings Provision LatinIME DocumentsUI ExternalStorageProvider MediaProvider \
    DownloadProvider DownloadProviderUi CalendarProvider ContactsProvider UserDictionaryProvider \
    BlockedNumberProvider CertInstaller KeyChain FusedLocation InputDevices VpnDialogs PacProcessor ProxyHandler \
    HTMLViewer WallpaperCropper Browser2 DeskClock Gallery2 Music

# --- Graphics: no GPU. gralloc's framebuffer for the screen, SwiftShader for apps that open GLES. ---
PRODUCT_PACKAGES += \
    android.hardware.graphics.allocator@2.0-impl android.hardware.graphics.mapper@2.0-impl \
    android.hardware.graphics.composer@2.1-impl \
    libEGL_swiftshader libGLESv1_CM_swiftshader libGLESv2_swiftshader
PRODUCT_PACKAGES += libRS librs_jni libRS_internal libRSDriver libRSCpuRef libRSCacheDir libbcc bcc ld.mc \
    libclcore.bc libclcore_neon.bc

# --- Keys and sound (sound goes nowhere, but players keep running) ---
PRODUCT_PACKAGES += android.hardware.keymaster@3.0-impl android.hardware.audio@5.0-impl \
    android.hardware.audio.effect@5.0-impl audio.primary.default
PRODUCT_COPY_FILES += \
    frameworks/av/services/audiopolicy/config/audio_policy_configuration_generic.xml:$(TARGET_COPY_OUT_VENDOR)/etc/audio_policy_configuration.xml \
    frameworks/av/services/audiopolicy/config/primary_audio_policy_configuration.xml:$(TARGET_COPY_OUT_VENDOR)/etc/primary_audio_policy_configuration.xml \
    frameworks/av/services/audiopolicy/config/r_submix_audio_policy_configuration.xml:$(TARGET_COPY_OUT_VENDOR)/etc/r_submix_audio_policy_configuration.xml \
    frameworks/av/services/audiopolicy/config/audio_policy_volumes.xml:$(TARGET_COPY_OUT_VENDOR)/etc/audio_policy_volumes.xml \
    frameworks/av/services/audiopolicy/config/surround_sound_configuration_5_0.xml:$(TARGET_COPY_OUT_VENDOR)/etc/surround_sound_configuration_5_0.xml \
    device/pw5/media_codecs.xml:$(TARGET_COPY_OUT_VENDOR)/etc/media_codecs.xml \
    frameworks/av/media/libstagefright/data/media_codecs_google_audio.xml:$(TARGET_COPY_OUT_VENDOR)/etc/media_codecs_google_audio.xml \
    frameworks/av/media/libstagefright/data/media_codecs_google_video_le.xml:$(TARGET_COPY_OUT_VENDOR)/etc/media_codecs_google_video_le.xml \
    frameworks/av/services/audiopolicy/config/default_volume_tables.xml:$(TARGET_COPY_OUT_VENDOR)/etc/default_volume_tables.xml \
    frameworks/av/media/libeffects/data/audio_effects.xml:$(TARGET_COPY_OUT_VENDOR)/etc/audio_effects.xml

PRODUCT_COPY_FILES += \
    device/pw5/pw5_hardware.xml:system/etc/permissions/pw5_hardware.xml \
    frameworks/native/data/etc/android.software.webview.xml:system/etc/permissions/android.software.webview.xml \
    system/core/rootdir/etc/hosts:system/etc/hosts \
    system/core/rootdir/etc/public.libraries.android.txt:system/etc/public.libraries.txt \
    system/core/rootdir/init.zygote32.rc:root/init.zygote32.rc \
    frameworks/base/config/preloaded-classes:system/etc/preloaded-classes \
    frameworks/base/config/dirty-image-objects:system/etc/dirty-image-objects

# The CPU is slow and there is storage to spare: compile what the user opens, and the system server
PRODUCT_DEXPREOPT_SPEED_APPS += SystemUI Launcher3GoIconRecents LatinIME Settings SettingsProvider DeskClock Gallery2 Music \
    Browser2 DocumentsUI MediaProvider ExternalStorageProvider PackageInstaller PermissionController webview
PRODUCT_SYSTEM_SERVER_COMPILER_FILTER := speed

PRODUCT_DEFAULT_PROPERTY_OVERRIDES += ro.zygote=zygote32

# Low memory. lmkd is patched to watch /proc/meminfo itself (see apply_patches.py).
PRODUCT_PROPERTY_OVERRIDES += \
    ro.config.low_ram=true \
    ro.config.per_app_memcg=false \
    ro.lmk.kill_heaviest_task=false \
    ro.config.max_starting_bg=2 \
    ro.logd.size.stats=64K \
    dalvik.vm.heapstartsize=8m \
    dalvik.vm.heapgrowthlimit=96m \
    dalvik.vm.heapsize=192m \
    dalvik.vm.heaptargetutilization=0.75 \
    dalvik.vm.heapminfree=512k \
    dalvik.vm.heapmaxfree=8m \
    dalvik.vm.dex2oat-threads=2 \
    dalvik.vm.madvise-random=true \
    pm.dexopt.shared=quicken \
    pm.dexopt.install=quicken

PRODUCT_PROPERTY_OVERRIDES += \
    ro.sf.lcd_density=240 \
    ro.opengles.version=196608 \
    ro.zygote.disable_gl_preload=1 \
    ro.hardware.egl=swiftshader \
    qemu.hw.mainkeys=0 \
    persist.sys.timezone=UTC \
    debug.sf.nobootanimation=1 \
    config.disable_systemtextclassifier=true \
    config.disable_cameraservice=true \
    config.disable_otadexopt=true
PRODUCT_PACKAGES += gralloc.default libstdc++ pw5-bootanim
