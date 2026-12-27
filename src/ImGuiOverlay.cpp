#include "ImGuiOverlay.h"

#include <algorithm>
#include <chrono>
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
    if (g_initialized && g_lastDrawFrame.time_since_epoch().count() != 0 &&
        std::chrono::steady_clock::now() - g_lastDrawFrame > std::chrono::milliseconds(1800)) {
        ImGui_ImplRenderWare_Shutdown();
        g_initialized = false;
        g_lastDrawFrame = {};
    }
    if (g_initialized) return true;

    if (!ImGui_ImplRenderWare_Init(&DrawFrame)) {
        g_initialized = false;
        return false;
    }

    // The host renderer already supports ImGui 1.92+ texture create/update/destroy.
    // Use Android's bundled Roboto family to avoid shipping extra font assets.
    silta::InitOptions options;
    options.theme = silta::Theme::dark(silta::BaseColor::zinc)
                        .with_primary(silta::Color::from_hex("#8B5CF6"));
    options.scale = g_state ? g_state->uiScale : 1.0f;
    options.regular.path = "/system/fonts/Roboto-Regular.ttf";
    options.medium.path = "/system/fonts/Roboto-Medium.ttf";
    options.semibold.path = "/system/fonts/Roboto-Bold.ttf";
    options.system_fallback = false;
    options.style_imgui = false;
    silta::init(options);

    ApplyMaterialFlatTheme(g_state ? g_state->uiScale : 1.0f);
    g_initialized = true;
    return true;
}

void RenderOverlayFrame(int, int) {}

bool HandleOverlayTouch(int, float, float) { return false; }

void OnRenderWareBackendReset() {
    g_initialized = false;
    g_lastDrawFrame = {};
}

void ShutdownOverlay() {
    if (g_initialized) ImGui_ImplRenderWare_Shutdown();
    g_initialized = false;
    g_lastDrawFrame = {};
}

} // namespace damz::ui
