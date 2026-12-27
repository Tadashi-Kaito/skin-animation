#include "ImGuiOverlay.h"

#include <android/log.h>
#include <atomic>
#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <ctime>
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
constexpr int kTouchCancel  = 4;

// Keep visibility gating deliberately small and deterministic.
constexpr long long kTimerStallTimeoutMs = 1800;

static const char* kUiLogPaths[] = {
    "/storage/emulated/0/Android_unprotected/data/com.rockstargames.gtasa/files/DamzMods/SkinAnimation/DamzSkinAnimation_UI.log",
    "/storage/emulated/0/Android/data/com.rockstargames.gtasa/files/DamzMods/SkinAnimation/DamzSkinAnimation_UI.log",
};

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

// Menu/in-game detection symbols (resolved with aml->GetLib matching main.cpp)
static bool g_gameSymbolsResolved = false;
static uintptr_t g_gameLibBase = 0;
static volatile uint8_t* g_userPause = nullptr;
static volatile uint8_t* g_codePause = nullptr;
static volatile uint32_t* g_timerMs = nullptr;
static bool g_hasTimerBaseline = false;
static bool g_timerEverAdvanced = false;
static uint32_t g_lastTimerMs = 0;
static std::chrono::steady_clock::time_point g_lastTimerChangeAt {};

static bool g_lastLoggedVisible = false;
static const char* g_lastHideReason = "init";
static int g_uiLogLines = 0;

static std::mutex g_touchMutex;
static std::vector<QueuedTouch> g_touchQueue;
static std::atomic<bool> g_gameSessionActive { false };
static std::atomic<bool> g_isVisibleNow { false };
static std::atomic<bool> g_wantCaptureMouse { false };
static std::atomic<bool> g_capturedCurrentTouch { false };

static void WriteUiLog(const char* fmt, ...) {
    char msg[512];
    va_list args;
    va_start(args, fmt);
    std::vsnprintf(msg, sizeof(msg), fmt, args);
    va_end(args);

    __android_log_print(ANDROID_LOG_INFO, OVERLAY_TAG, "%s", msg);

    if (g_uiLogLines >= 200) return;
    ++g_uiLogLines;

    std::time_t now = std::time(nullptr);
    std::tm tmBuf {};
    localtime_r(&now, &tmBuf);
    char ts[32];
    std::strftime(ts, sizeof(ts), "%Y-%m-%d %H:%M:%S", &tmBuf);

    for (const char* path : kUiLogPaths) {
        FILE* f = std::fopen(path, "a");
        if (f) {
            std::fprintf(f, "[%s] %s\n", ts, msg);
            std::fclose(f);
            break;
        }
    }
}

static void LogVisibilityTransition(bool visible, const char* reason, long long pauseStableMs = 0) {
    if (visible == g_lastLoggedVisible && (visible || reason == g_lastHideReason)) {
        return;
    }
    g_lastLoggedVisible = visible;
    if (!visible) {
        g_lastHideReason = reason;
    }
    WriteUiLog("Overlay -> %s (reason=%s, model=%d, userPause=%d, codePause=%d, timer=%u, pauseCandidate=%d, pauseStableMs=%lld, touchHook=%d)",
               visible ? "VISIBLE" : "HIDDEN",
               reason ? reason : "ok",
               g_state ? g_state->activeModelIndex : -1,
               g_userPause ? static_cast<int>(*g_userPause) : -1,
               g_codePause ? static_cast<int>(*g_codePause) : -1,
               g_timerMs ? *g_timerMs : 0u,
               g_pauseCandidate ? 1 : 0,
               pauseStableMs,
               g_touchHookInstalled ? 1 : 0);
}

static void ResolveGameStateSymbols() {
    if (g_gameSymbolsResolved || !aml) return;
    if (!g_gameLibBase) {
        g_gameLibBase = aml->GetLib("libGTASA.so");
    }
    if (!g_gameLibBase) return;

    g_userPause = reinterpret_cast<volatile uint8_t*>(aml->GetSym(g_gameLibBase, "_ZN6CTimer11m_UserPauseE"));
    g_codePause = reinterpret_cast<volatile uint8_t*>(aml->GetSym(g_gameLibBase, "_ZN6CTimer11m_CodePauseE"));
    g_timerMs = reinterpret_cast<volatile uint32_t*>(aml->GetSym(g_gameLibBase, "_ZN6CTimer22m_snTimeInMillisecondsE"));
    g_gameSymbolsResolved = true;

    WriteUiLog("Menu-guard symbols: gameBase=0x%lx userPause=%p codePause=%p timerMs=%p",
               static_cast<unsigned long>(g_gameLibBase),
               const_cast<const uint8_t*>(g_userPause),
               const_cast<const uint8_t*>(g_codePause),
               const_cast<const uint32_t*>(g_timerMs));
}

static bool IsActivelyInGame() {
    if (!g_state) {
        LogVisibilityTransition(false, "ui_not_initialized");
        return false;
    }

    ResolveGameStateSymbols();

    // Simple native game-state checks only: no player-pointer hook, no
    // debounce state machine, and no menu/session heuristics.
    if (g_userPause && *g_userPause == 1) {
        LogVisibilityTransition(false, "user_pause");
        return false;
    }
    if (g_codePause && *g_codePause == 1) {
        LogVisibilityTransition(false, "code_pause");
        return false;
    }

    // A frozen game timer indicates a pause/front-end screen. Use a generous
    // timeout so ordinary low-FPS frames do not hide the floating control.
    if (g_timerMs) {
        const auto nowClock = std::chrono::steady_clock::now();
        const uint32_t nowTimer = *g_timerMs;
        if (!g_hasTimerBaseline) {
            g_lastTimerMs = nowTimer;
            g_lastTimerChangeAt = nowClock;
            g_hasTimerBaseline = true;
        } else if (nowTimer != g_lastTimerMs) {
            g_lastTimerMs = nowTimer;
            g_lastTimerChangeAt = nowClock;
            g_timerEverAdvanced = true;
        } else if (g_timerEverAdvanced) {
            const auto stalledMs =
                std::chrono::duration_cast<std::chrono::milliseconds>(
                    nowClock - g_lastTimerChangeAt).count();
            if (stalledMs >= kTimerStallTimeoutMs) {
                LogVisibilityTransition(false, "timer_stalled", stalledMs);
                return false;
            }
        }
    }

    LogVisibilityTransition(true, "gameplay");
    return true;
}

static void HookedAndTouchEvent(int type, int fingerId, int x, int y) {
    const bool active = g_isVisibleNow.load(std::memory_order_relaxed);

    if (active && g_imguiInitialized && fingerId == 0) {
        int action = -1;
        if (type == kTouchPush) {
            action = 0;
        } else if (type == kTouchRelease || type == kTouchCancel) {
            // Android sends cancel (4) when the OS interrupts an active touch.
            // Treat it as release so ImGui never keeps a stuck finger-down state.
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
                     fx >= g_state->toggleBtnX - 20.0f &&
                     fx <= g_state->toggleBtnX + 136.0f * scale &&
                     fy >= g_state->toggleBtnY - 20.0f &&
                     fy <= g_state->toggleBtnY + 66.0f * scale);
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

    if (!g_gameLibBase) {
        g_gameLibBase = aml->GetLib("libGTASA.so");
    }
    if (!g_gameLibBase) return;

    const uintptr_t touchAddr = aml->GetSym(g_gameLibBase, "_Z14AND_TouchEventiiii");
    if (!touchAddr) {
        WriteUiLog("Touch hook skipped: _Z14AND_TouchEventiiii not found.");
        return;
    }

    if (aml->Hook(reinterpret_cast<void*>(touchAddr),
                  reinterpret_cast<void*>(&HookedAndTouchEvent),
                  &g_originalTouchEvent)) {
        g_touchHookInstalled = true;
        WriteUiLog("Touch hook installed on AND_TouchEvent at 0x%lx.",
                   static_cast<unsigned long>(touchAddr));
    } else {
        WriteUiLog("Touch hook FAILED on AND_TouchEvent at 0x%lx.",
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
    io.FontGlobalScale = 1.60f * g_state->uiScale;

    ApplyMaterialFlatTheme(g_state->uiScale);

    if (!ImGui_ImplOpenGL3_Init("#version 300 es")) {
        WriteUiLog("ERROR: ImGui_ImplOpenGL3_Init failed.");
        ImGui::DestroyContext();
        return false;
    }

    g_imguiInitialized = true;
    WriteUiLog("Dear ImGui initialized (%dx%d).", width, height);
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

void SetOverlayGameSessionActive(bool active) {
    const bool previous = g_gameSessionActive.exchange(active, std::memory_order_relaxed);
    if (previous != active) {
        WriteUiLog("Gameplay player availability -> %s.", active ? "active" : "inactive");
    }
}

void InitializeOverlay(SkinAnimMenuState* state, const SkinAnimMenuCallbacks* callbacks) {
    g_state = state;
    if (callbacks) {
        g_callbacks = *callbacks;
    }
    WriteUiLog("InitializeOverlay called.");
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
