# The FUSE server of Android 8.1. Android 10 only mounts sdcardfs, which the Kindle kernel does not have.
LOCAL_PATH := $(call my-dir)

include $(CLEAR_VARS)

LOCAL_SRC_FILES := sdcard.cpp fuse.cpp
LOCAL_MODULE := pw5-sdcard
LOCAL_CFLAGS := -Wall -Wno-unused-parameter
LOCAL_SHARED_LIBRARIES := libbase libcutils libminijail libpackagelistparser


include $(BUILD_EXECUTABLE)
