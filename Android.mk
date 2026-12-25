LOCAL_PATH := $(call my-dir)
include $(CLEAR_VARS)
LOCAL_MODULE := DamzSkinAnimation64
LOCAL_CPPFLAGS := -std=c++17 -Wall -Wextra -fvisibility=hidden
LOCAL_C_INCLUDES := $(LOCAL_PATH) $(LOCAL_PATH)/mod
LOCAL_SRC_FILES := src/main.cpp src/SkinNameResolver.cpp src/IFPInspector.cpp src/IFPBlockRewriter.cpp
LOCAL_LDLIBS := -llog
include $(BUILD_SHARED_LIBRARY)
