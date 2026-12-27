#include "ImGuiOverlay.h"

#include <algorithm>
#include <chrono>
#include <mod/amlmod.h>
#include <plugin-sdk/game_sa/base/Timer.h>
#include <plugin-sdk/game_sa/engine/MobileMenu.h>
#include <plugin-sdk/renderware/imgui/imgui_impl_renderware.h>
#include "imgui.h"

namespace damz::ui {
namespace {
static SkinAnimMenuState* g_state = nullptr;
static SkinAnimMenuCallbacks g_callbacks {};
static bool g_initialized = false;
static std::chrono::steady_clock::time_point g_lastDrawFrame{};

static bool IsGameplayActive() {
    // Match the proven Your-Wm Android 2.10 policy:
    // use MobileMenu's real map/main-menu state, not a transient player pointer
    // or a raw pause byte sampled from eglSwapBuffers.
    if (gMobileMenu.IsMainMenuScreen()) return false;
    if (gMobileMenu.m_bOpenMenuMap) return false;
    if (CTimer::IsPaused()) return false;
    return true;
}

static void DrawFrame() {
    if (!g_state) return;
    g_lastDrawFrame = std::chrono::steady_clock::now();
    // Keep the floating Anim control alive across Android activity teardown/re-entry.
    // A stale pause flag must not suppress the only way to reopen the menu.
    if (!IsGameplayActive()) g_state->menuOpen = false;
    DrawSkinAnimMenu(*g_state, g_callbacks);
}
} // namespace

void SetOverlayGameSessionActive(bool) {
    // Retained for ABI/source compatibility with the animation game-loop probe.
    // UI visibility is determined by MobileMenu/CTimer, not player-pointer timing.
}

bool InitializeOverlay(SkinAnimMenuState* state,
                       const SkinAnimMenuCallbacks* callbacks) {
    g_state = state;
    if (callbacks) g_callbacks = *callbacks;
    // Android can suspend/resume the activity and recreate its rendering surface
    // without a matching RenderWare reset event. If our callback stopped receiving
    // frames, rebuild the ImGui client so the floating Anim control is registered again.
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
    ApplyMaterialFlatTheme(g_state ? g_state->uiScale : 1.0f);
    g_initialized = true;
    return true;
}

void RenderOverlayFrame(int, int) {
    // RenderWare backend owns frame timing, rendering and touch dispatch.
}

bool HandleOverlayTouch(int, float, float) {
    // Touch is routed by ImGui_ImplRenderWare's shared Android touch coordinator.
    return false;
}

// Called by the pinned RenderWare backend's shared-coordinator reset callback.
// The backend destroys its ImGui context itself; allow the next game draw/init event
// to recreate it instead of leaving our wrapper's initialized flag stale.
void OnRenderWareBackendReset() {
    // Keep the registered state/callback pointers; only the backend ImGui context
    // was destroyed and will be recreated on the next draw/init event.
    g_initialized = false;
    g_lastDrawFrame = {};
}

void ShutdownOverlay() {
    if (g_initialized) ImGui_ImplRenderWare_Shutdown();
    g_initialized = false;
    g_lastDrawFrame = {};
}

} // namespace damz::ui
