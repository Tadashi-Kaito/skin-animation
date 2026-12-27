#include "ImGuiOverlay.h"

#include <algorithm>
#include <chrono>
#include <EGL/egl.h>
#include <mod/amlmod.h>
#include <plugin-sdk/game_sa/base/Timer.h>
#include <plugin-sdk/game_sa/engine/MobileMenu.h>
#include <plugin-sdk/renderware/imgui/imgui_impl_renderware.h>
#include "imgui.h"
#include "silta/context.hpp"
#include "silta/theme.hpp"

namespace damz::ui {
namespace {
static SkinAnimMenuState* g_state = nullptr;
static SkinAnimMenuCallbacks g_callbacks {};
static bool g_initialized = false;
static std::chrono::steady_clock::time_point g_lastDrawFrame{};
static EGLContext g_renderContext = EGL_NO_CONTEXT;

static bool IsGameplayActive() {
    if (gMobileMenu.IsMainMenuScreen()) return false;
    if (gMobileMenu.m_bOpenMenuMap) return false;
    if (CTimer::IsPaused()) return false;
    return true;
}

static void DrawFrame() {
    if (!g_state) return;
    g_lastDrawFrame = std::chrono::steady_clock::now();
    if (!IsGameplayActive()) g_state->menuOpen = false;
    // Silta shares the host ImGui context and RenderWare draw lists.
    silta::begin_frame();
    DrawSkinAnimMenu(*g_state, g_callbacks);
    silta::end_frame();
}
} // namespace

void SetOverlayGameSessionActive(bool) {}

bool InitializeOverlay(SkinAnimMenuState* state,
                       const SkinAnimMenuCallbacks* callbacks) {
    g_state = state;
    if (callbacks) g_callbacks = *callbacks;
    // Android may recreate the EGL context while the plugin and shared RenderWare
    // coordinator remain alive. A live callback timestamp alone cannot detect that
    // case, so compare the actual current context on every game drawing event.
    const EGLContext currentContext = eglGetCurrentContext();
    if (g_initialized && currentContext != EGL_NO_CONTEXT &&
        g_renderContext != EGL_NO_CONTEXT && currentContext != g_renderContext) {
        ImGui_ImplRenderWare_Shutdown();
        g_initialized = false;
        g_lastDrawFrame = {};
        g_renderContext = EGL_NO_CONTEXT;
    }
    // If the backend is marked initialized but its EGL context was never
    // recorded, discard it instead of assuming it belongs to the current surface.
    if (g_initialized && currentContext != EGL_NO_CONTEXT && g_renderContext == EGL_NO_CONTEXT) {
        ImGui_ImplRenderWare_Shutdown();
        g_initialized = false;
        g_lastDrawFrame = {};
    }

    if (g_initialized && g_lastDrawFrame.time_since_epoch().count() != 0 &&
        std::chrono::steady_clock::now() - g_lastDrawFrame > std::chrono::milliseconds(1800)) {
        ImGui_ImplRenderWare_Shutdown();
        g_initialized = false;
        g_lastDrawFrame = {};
        g_renderContext = EGL_NO_CONTEXT;
    }
    if (g_initialized) return true;

    // RenderWare's ImGui backend must only be created while GTA owns a live
    // EGL context. Process hooks can still run while Android is backgrounded.
    if (currentContext == EGL_NO_CONTEXT) return false;

    if (!ImGui_ImplRenderWare_Init(&DrawFrame)) {
        g_initialized = false;
        g_renderContext = EGL_NO_CONTEXT;
        return false;
    }

    const EGLContext initializedContext = eglGetCurrentContext();
    if (initializedContext == EGL_NO_CONTEXT || initializedContext != currentContext) {
        ImGui_ImplRenderWare_Shutdown();
        g_initialized = false;
        g_lastDrawFrame = {};
        g_renderContext = EGL_NO_CONTEXT;
        return false;
    }

    // The host renderer already supports ImGui 1.92+ texture create/update/destroy.
    // Use Android's bundled Roboto family to avoid shipping extra font assets.
    silta::InitOptions options;
    options.theme = silta::Theme::dark(silta::BaseColor::zinc)
                        .with_primary(silta::Color::hex(0x8B5CF6));
    options.scale = g_state ? g_state->uiScale : 1.0f;
    options.regular.path = "/system/fonts/Roboto-Regular.ttf";
    options.medium.path = "/system/fonts/Roboto-Medium.ttf";
    options.semibold.path = "/system/fonts/Roboto-Bold.ttf";
    options.system_fallback = false;
    options.style_imgui = false;
    silta::init(options);

    ApplyMaterialFlatTheme(g_state ? g_state->uiScale : 1.0f);
    g_renderContext = eglGetCurrentContext();
    g_initialized = true;
    return true;
}

void RenderOverlayFrame(int, int) {}

bool HandleOverlayTouch(int, float, float) { return false; }

void OnRenderWareBackendReset() {
    g_initialized = false;
    g_lastDrawFrame = {};
    g_renderContext = EGL_NO_CONTEXT;
}

void ShutdownOverlay() {
    if (g_initialized) ImGui_ImplRenderWare_Shutdown();
    g_initialized = false;
    g_lastDrawFrame = {};
    g_renderContext = EGL_NO_CONTEXT;
}

} // namespace damz::ui
