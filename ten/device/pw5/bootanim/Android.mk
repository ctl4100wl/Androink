LOCAL_PATH := $(call my-dir)

include $(CLEAR_VARS)

LOCAL_SRC_FILES := bootanim.cpp
LOCAL_MODULE := pw5-bootanim
LOCAL_CFLAGS := -O2 -Wall -Wno-unused-parameter
LOCAL_SHARED_LIBRARIES := libbinder libcutils libgui libui libutils

include $(BUILD_EXECUTABLE)
