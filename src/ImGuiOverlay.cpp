#include "ImGuiOverlay.h"

#include <android/log.h>
#include <GLES3/gl3.h>
#include "imgui.h"
#include "backends/imgui_impl_opengl3.h"

#define OVERLAY_TAG "DamzSkinAnimUI"

namespace damz::ui {
namespace {

static SkinAnimMenuState* g_state = nullptr;
static SkinAnimMenuCallbacks g_callbacks {};
static bool g_imguiInitialized = false;

static bool EnsureImGuiReady(int width, int height) {
    if (g_imguiInitialized) return true;
    if (width <= 0 || height <= 0 || !g_state) return false;

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();

    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.LogFilename = nullptr;
    io.DisplaySize = ImVec2(static_cast<float>(width), static_cast<float>(height));
    io.ConfigFlags |= ImGuiConfigFlags_IsTouchScreen;

    ApplyMaterialFlatTheme(g_state->uiScale);

    if (!ImGui_ImplOpenGL3_Init("#version 300 es")) {
        __android_log_print(ANDROID_LOG_ERROR, OVERLAY_TAG, "ImGui_ImplOpenGL3_Init failed.");
        ImGui::DestroyContext();
        return false;
    }

    g_imguiInitialized = true;
    __android_log_print(ANDROID_LOG_INFO, OVERLAY_TAG,
                        "Dear ImGui Material Flat overlay initialized (%dx%d).", width, height);
    return true;
}

} // namespace

void InitializeOverlay(SkinAnimMenuState* state, const SkinAnimMenuCallbacks* callbacks) {
    g_state = state;
    if (callbacks) {
        g_callbacks = *callbacks;
    }
}

void RenderOverlayFrame(int viewportWidth, int viewportHeight) {
    if (!g_state) return;
    if (!EnsureImGuiReady(viewportWidth, viewportHeight)) return;

    ImGuiIO& io = ImGui::GetIO();
    io.DisplaySize = ImVec2(static_cast<float>(viewportWidth), static_cast<float>(viewportHeight));
    io.DeltaTime = 1.0f / 60.0f;

    ImGui_ImplOpenGL3_NewFrame();
    ImGui::NewFrame();

    DrawSkinAnimMenu(*g_state, g_callbacks);

    ImGui::Render();
    ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
}

bool HandleOverlayTouch(int action, float x, float y) {
    if (!g_imguiInitialized) return false;
    ImGuiIO& io = ImGui::GetIO();

    io.AddMouseSourceEvent(ImGuiMouseSource_TouchScreen);
    io.AddMousePosEvent(x, y);

    if (action == 0) {
        io.AddMouseButtonEvent(0, true);
    } else if (action == 1) {
        io.AddMouseButtonEvent(0, false);
    }

    return io.WantCaptureMouse;
}

void ShutdownOverlay() {
    if (!g_imguiInitialized) return;
    ImGui_ImplOpenGL3_Shutdown();
    ImGui::DestroyContext();
    g_imguiInitialized = false;
}

} // namespace damz::ui
