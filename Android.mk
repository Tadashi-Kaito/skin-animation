LOCAL_PATH := $(call my-dir)
IMGUI_DIR := $(LOCAL_PATH)/third_party/imgui

include $(CLEAR_VARS)
LOCAL_MODULE := DamzSkinAnimation64
LOCAL_CPPFLAGS := -std=c++17 -Wall -Wextra -fvisibility=hidden -DIMGUI_IMPL_OPENGL_ES3 -DIMGUI_DISABLE_DEMO_WINDOWS
LOCAL_C_INCLUDES := $(LOCAL_PATH) $(LOCAL_PATH)/mod $(IMGUI_DIR) $(IMGUI_DIR)/backends
LOCAL_SRC_FILES := \
    src/main.cpp \
    src/SkinNameResolver.cpp \
    src/IFPInspector.cpp \
    src/IFPBlockRewriter.cpp \
    src/SkinAnimMenu.cpp \
    src/ImGuiOverlay.cpp \
    third_party/imgui/imgui.cpp \
    third_party/imgui/imgui_draw.cpp \
    third_party/imgui/imgui_tables.cpp \
    third_party/imgui/imgui_widgets.cpp \
    third_party/imgui/backends/imgui_impl_opengl3.cpp
LOCAL_LDLIBS := -llog -lEGL -lGLESv3
include $(BUILD_SHARED_LIBRARY)
