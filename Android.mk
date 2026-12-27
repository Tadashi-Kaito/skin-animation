LOCAL_PATH := $(call my-dir)
BASE := $(LOCAL_PATH)/.deps/gtasa-android-plugins-base
IMGUI_DIR := $(BASE)/mod/thirdparty/imgui

include $(CLEAR_VARS)
LOCAL_MODULE := DamzSkinAnimation64
LOCAL_CPPFLAGS := -std=c++17 -Wall -Wextra -fvisibility=hidden -fvisibility-inlines-hidden -DIMGUI_DISABLE_DEMO_WINDOWS
LOCAL_C_INCLUDES := $(LOCAL_PATH) $(LOCAL_PATH)/mod $(BASE) $(BASE)/plugin-sdk $(BASE)/mod/thirdparty $(IMGUI_DIR)
LOCAL_SRC_FILES := \
    src/main.cpp \
    src/SkinNameResolver.cpp \
    src/IFPInspector.cpp \
    src/IFPBlockRewriter.cpp \
    src/SkinAnimMenu.cpp \
    src/ImGuiOverlay.cpp \
    .deps/gtasa-android-plugins-base/mod/thirdparty/imgui/imgui.cpp \
    .deps/gtasa-android-plugins-base/mod/thirdparty/imgui/imgui_draw.cpp \
    .deps/gtasa-android-plugins-base/mod/thirdparty/imgui/imgui_tables.cpp \
    .deps/gtasa-android-plugins-base/mod/thirdparty/imgui/imgui_widgets.cpp \
    .deps/gtasa-android-plugins-base/plugin-sdk/renderware/imgui/imgui_impl_renderware.cpp \
    .deps/gtasa-android-plugins-base/plugin-sdk/renderware/imgui/imgui_shared.cpp \
    .deps/gtasa-android-plugins-base/mod/logger.cpp
LOCAL_LDLIBS := -llog -landroid
include $(BUILD_SHARED_LIBRARY)
