LOCAL_PATH := $(call my-dir)
BASE := $(LOCAL_PATH)/.deps/gtasa-android-plugins-base
IMGUI_DIR := $(BASE)/mod/thirdparty/imgui
SILTA_DIR := $(LOCAL_PATH)/.deps/Silta

include $(CLEAR_VARS)
LOCAL_MODULE := DamzSkinAnimation64
LOCAL_CPPFLAGS := -std=c++20 -Wall -Wextra -fvisibility=hidden -fvisibility-inlines-hidden -DIMGUI_DISABLE_DEMO_WINDOWS
LOCAL_C_INCLUDES := $(LOCAL_PATH) $(LOCAL_PATH)/mod $(BASE) $(BASE)/plugin-sdk $(BASE)/mod/thirdparty $(IMGUI_DIR) $(SILTA_DIR)/include $(SILTA_DIR)/src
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
    .deps/gtasa-android-plugins-base/mod/logger.cpp \
    .deps/Silta/src/color.cpp \
    .deps/Silta/src/theme.cpp \
    .deps/Silta/src/per_context.cpp \
    .deps/Silta/src/fonts.cpp \
    .deps/Silta/src/shaper.cpp \
    .deps/Silta/src/context.cpp \
    .deps/Silta/src/anim.cpp \
    .deps/Silta/src/layout.cpp \
    .deps/Silta/src/draw.cpp \
    .deps/Silta/src/icons.cpp \
    .deps/Silta/src/text.cpp \
    .deps/Silta/src/text_edit.cpp \
    .deps/Silta/src/texture.cpp \
    .deps/Silta/src/components/button.cpp \
    .deps/Silta/src/components/badge.cpp \
    .deps/Silta/src/components/card.cpp \
    .deps/Silta/src/components/switch.cpp \
    .deps/Silta/src/components/input.cpp \
    .deps/Silta/src/components/separator.cpp \
    .deps/Silta/src/components/overlay.cpp \
    .deps/Silta/src/components/controls.cpp \
    .deps/Silta/src/components/panels.cpp \
    .deps/Silta/src/components/toast.cpp
LOCAL_LDLIBS := -llog -landroid -lEGL
include $(BUILD_SHARED_LIBRARY)
