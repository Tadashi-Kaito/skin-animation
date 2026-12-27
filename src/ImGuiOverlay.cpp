#include "ImGuiOverlay.h"

#include <android/log.h>
#include <atomic>
#include <mutex>
#include <vector>
#include <GLES3/gl3.h>
#include <mod/amlmod.h>
#include "imgui.h"
#include "backends/imgui_impl_opengl3.h"

#define OVERLAY_TAG "DamzSkinAnimUI"

namespace damz::ui {
namespace {

constexpr int kTouchRelease = 1;
constexpr int kTouchPush    = 2;
constexpr int kTouchMove    = 3;

// Hide quickly when CTimer stalls (map/pause/main menu) and require a few
// consecutive live ticks before showing so transition frames never flash.
constexpr int kMaxStalledFramesBeforeHide = 1;
constexpr int kMinActiveFramesToShow      = 3;

struct QueuedTouch {
    int action; // 0 = down, 1 = up, 2 = move
    float x;
    float y;
};

using TouchEventFn = void (*)(int, int, int, int);

static SkinAnimMenuState* g_state = nullptr;
static SkinAnimMenuCallbacks g_callbacks {};
static bool g_imguiInitialized = false;
static bool g_touchHookInstalled = false;
static void* g_originalTouchEvent = nullptr;

// Menu/in-game detection symbols (zero hardcoded offsets)
static bool g_gameSymbolsResolved = false;
static volatile uint8_t* g_userPause = nullptr;
static volatile uint8_t* g_codePause = nullptr;
static volatile uint32_t* g_timerMs = nullptr;
static uint32_t g_lastTimerMs = 0;
static bool g_hasTimerBaseline = false;
static int g_stalledFrames = 0;
static int g_activeFrames = 0;
static bool g_lastLoggedVisible = false;
static const char* g_lastHideReason = "init";

static std::mutex g_touchMutex;
static std::vector<QueuedTouch> g_touchQueue;
static std::atomic<bool> g_isVisibleNow { false };
static std::atomic<bool> g_wantCaptureMouse { false };
static std::atomic<bool> g_capturedCurrentTouch { false };

static void LogVisibilityTransition(bool visible, const char* reason) {
    if (visible == g_lastLoggedVisible && (visible || reason == g_lastHideReason)) {
        return;
    }
    g_lastLoggedVisible = visible;
    if (!visible) {
        g_lastHideReason = reason;
    }
    __android_log_print(ANDROID_LOG_INFO, OVERLAY_TAG,
                        "Overlay -> %s (reason=%s, model=%d, userPause=%d, codePause=%d, timer=%u)",
                        visible ? "VISIBLE" : "HIDDEN",
                        reason ? reason : "ok",
                        g_state ? g_state->activeModelIndex : -1,
                        g_userPause ? static_cast<int>(*g_userPause) : -1,
                        g_codePause ? static_cast<int>(*g_codePause) : -1,
                        g_timerMs ? *g_timerMs : 0u);
}

static void ResolveGameStateSymbols() {
    if (g_gameSymbolsResolved || !aml) return;
    void* gameLib = aml->GetLibHandle("libGTASA.so");
    if (!gameLib) return;

    g_userPause = reinterpret_cast<volatile uint8_t*>(aml->GetSym(gameLib, "_ZN6CTimer11m_UserPauseE"));
    g_codePause = reinterpret_cast<volatile uint8_t*>(aml->GetSym(gameLib, "_ZN6CTimer11m_CodePauseE"));
    g_timerMs = reinterpret_cast<volatile uint32_t*>(aml->GetSym(gameLib, "_ZN6CTimer22m_snTimeInMillisecondsE"));
    g_gameSymbolsResolved = true;

    __android_log_print(ANDROID_LOG_INFO, OVERLAY_TAG,
                        "Menu-guard symbols: userPause=%p codePause=%p timerMs=%p",
                        const_cast<const uint8_t*>(g_userPause),
                        const_cast<const uint8_t*>(g_codePause),
                        const_cast<const uint32_t*>(g_timerMs));
}

static bool IsActivelyInGame() {
    if (!g_state || g_state->activeModelIndex < 0) {
        g_activeFrames = 0;
        g_stalledFrames = 0;
        g_hasTimerBaseline = false;
        LogVisibilityTransition(false, "no_model");
        return false;
    }

    ResolveGameStateSymbols();

    if (g_userPause && *g_userPause != 0) {
        g_activeFrames = 0;
        g_stalledFrames = 0;
        if (g_timerMs) {
            g_lastTimerMs = *g_timerMs;
            g_hasTimerBaseline = true;
        }
        LogVisibilityTransition(false, "user_pause");
        return false;
    }

    if (g_codePause && *g_codePause != 0) {
        g_activeFrames = 0;
        g_stalledFrames = 0;
        if (g_timerMs) {
            g_lastTimerMs = *g_timerMs;
            g_hasTimerBaseline = true;
        }
        LogVisibilityTransition(false, "code_pause");
        return false;
    }

    if (g_timerMs) {
        const uint32_t now = *g_timerMs;
        if (!g_hasTimerBaseline) {
            g_lastTimerMs = now;
            g_hasTimerBaseline = true;
            g_activeFrames = 0;
            g_stalledFrames = 0;
            LogVisibilityTransition(false, "timer_sync");
            return false;
        }

        if (now == g_lastTimerMs) {
            if (++g_stalledFrames > kMaxStalledFramesBeforeHide) {
                g_activeFrames = 0;
                LogVisibilityTransition(false, "timer_stalled");
                return false;
            }
        } else {
            g_lastTimerMs = now;
            g_stalledFrames = 0;
            if (g_activeFrames < kMinActiveFramesToShow) {
                ++g_activeFrames;
            }
        }

        if (g_activeFrames < kMinActiveFramesToShow) {
            LogVisibilityTransition(false, "warming_up");
            return false;
        }
    }

    LogVisibilityTransition(true, "in_game");
    return true;
}

static void HookedAndTouchEvent(int type, int fingerId, int x, int y) {
    const bool active = g_isVisibleNow.load(std::memory_order_relaxed);

    if (active && g_imguiInitialized && fingerId == 0) {
        int action = -1;
        if (type == kTouchPush) {
            action = 0;
        } else if (type == kTouchRelease) {
            action = 1;
        } else if (type == kTouchMove) {
            action = 2;
        }

        if (action >= 0) {
            const float fx = static_cast<float>(x);
            const float fy = static_cast<float>(y);

            {
                std::lock_guard<std::mutex> lock(g_touchMutex);
                if (g_touchQueue.size() < 64) {
                    g_touchQueue.push_back(QueuedTouch{ action, fx, fy });
                }
            }

            if (action == 0) {
                const float scale = (g_state ? g_state->uiScale : 1.0f);
                const bool overToggle =
                    (g_state != nullptr &&
                     fx >= g_state->toggleBtnX - 18.0f &&
                     fx <= g_state->toggleBtnX + 120.0f * scale &&
                     fy >= g_state->toggleBtnY - 18.0f &&
                     fy <= g_state->toggleBtnY + 64.0f * scale);
                const bool swallow = (g_state && g_state->menuOpen) ||
                                     g_wantCaptureMouse.load(std::memory_order_relaxed) ||
                                     overToggle;
                g_capturedCurrentTouch.store(swallow, std::memory_order_relaxed);
                if (swallow) return;
            } else if (action == 2) {
                if (g_capturedCurrentTouch.load(std::memory_order_relaxed) ||
                    g_wantCaptureMouse.load(std::memory_order_relaxed)) {
                    return;
                }
            } else if (action == 1) {
                const bool wasCaptured = g_capturedCurrentTouch.exchange(false, std::memory_order_relaxed);
                if (wasCaptured || g_wantCaptureMouse.load(std::memory_order_relaxed)) {
                    return;
                }
            }
        }
    }

    if (g_originalTouchEvent) {
        reinterpret_cast<TouchEventFn>(g_originalTouchEvent)(type, fingerId, x, y);
    }
}

static void TryInstallTouchHook() {
    if (g_touchHookInstalled || !aml) return;

    void* gameLib = aml->GetLibHandle("libGTASA.so");
    if (!gameLib) return;

    const uintptr_t touchAddr = aml->GetSym(gameLib, "_Z14AND_TouchEventiiii");
    if (!touchAddr) {
        __android_log_print(ANDROID_LOG_WARN, OVERLAY_TAG,
                            "Touch hook skipped: _Z14AND_TouchEventiiii symbol not found.");
        return;
    }

    if (aml->Hook(reinterpret_cast<void*>(touchAddr),
                  reinterpret_cast<void*>(&HookedAndTouchEvent),
                  &g_originalTouchEvent)) {
        g_touchHookInstalled = true;
        __android_log_print(ANDROID_LOG_INFO, OVERLAY_TAG,
                            "Touch hook installed on AND_TouchEvent at 0x%lx.",
                            static_cast<unsigned long>(touchAddr));
    }
}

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
    io.FontGlobalScale = 1.65f * g_state->uiScale;

    ApplyMaterialFlatTheme(g_state->uiScale);

    if (!ImGui_ImplOpenGL3_Init("#version 300 es")) {
        __android_log_print(ANDROID_LOG_ERROR, OVERLAY_TAG, "ImGui_ImplOpenGL3_Init failed.");
        ImGui::DestroyContext();
        return false;
    }

    g_imguiInitialized = true;
    __android_log_print(ANDROID_LOG_INFO, OVERLAY_TAG,
                        "Dear ImGui modern UI initialized (%dx%d).", width, height);
    return true;
}

static void FlushTouchQueueToImGui() {
    std::vector<QueuedTouch> batch;
    {
        std::lock_guard<std::mutex> lock(g_touchMutex);
        if (g_touchQueue.empty()) return;
        batch.swap(g_touchQueue);
    }

    ImGuiIO& io = ImGui::GetIO();
    io.AddMouseSourceEvent(ImGuiMouseSource_TouchScreen);
    for (const QueuedTouch& ev : batch) {
        io.AddMousePosEvent(ev.x, ev.y);
        if (ev.action == 0) {
            io.AddMouseButtonEvent(0, true);
        } else if (ev.action == 1) {
            io.AddMouseButtonEvent(0, false);
        }
    }
}

} // namespace

void InitializeOverlay(SkinAnimMenuState* state, const SkinAnimMenuCallbacks* callbacks) {
    g_state = state;
    if (callbacks) {
        g_callbacks = *callbacks;
    }
    ResolveGameStateSymbols();
    TryInstallTouchHook();
}

void RenderOverlayFrame(int viewportWidth, int viewportHeight) {
    if (!g_state) return;

    const bool visible = IsActivelyInGame();
    g_isVisibleNow.store(visible, std::memory_order_relaxed);
    if (!visible) {
        g_wantCaptureMouse.store(false, std::memory_order_relaxed);
        g_capturedCurrentTouch.store(false, std::memory_order_relaxed);
        return;
    }

    if (!g_touchHookInstalled) {
        TryInstallTouchHook();
    }

    if (!EnsureImGuiReady(viewportWidth, viewportHeight)) return;

    ImGuiIO& io = ImGui::GetIO();
    io.DisplaySize = ImVec2(static_cast<float>(viewportWidth), static_cast<float>(viewportHeight));
    io.DeltaTime = 1.0f / 60.0f;

    FlushTouchQueueToImGui();

    ImGui_ImplOpenGL3_NewFrame();
    ImGui::NewFrame();

    DrawSkinAnimMenu(*g_state, g_callbacks);

    ImGui::Render();
    g_wantCaptureMouse.store(io.WantCaptureMouse, std::memory_order_relaxed);
    ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
}

bool HandleOverlayTouch(int action, float x, float y) {
    if (!g_imguiInitialized || !g_isVisibleNow.load(std::memory_order_relaxed)) return false;
    std::lock_guard<std::mutex> lock(g_touchMutex);
    if (g_touchQueue.size() < 64) {
        g_touchQueue.push_back(QueuedTouch{ action, x, y });
    }
    return g_wantCaptureMouse.load(std::memory_order_relaxed);
}

void ShutdownOverlay() {
    if (!g_imguiInitialized) return;
    ImGui_ImplOpenGL3_Shutdown();
    ImGui::DestroyContext();
    g_imguiInitialized = false;
    g_isVisibleNow.store(false, std::memory_order_relaxed);
    g_wantCaptureMouse.store(false, std::memory_order_relaxed);
    g_capturedCurrentTouch.store(false, std::memory_order_relaxed);
}

} // namespace damz::ui
