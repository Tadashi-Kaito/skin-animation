#include "ImGuiOverlay.h"

#include <EGL/egl.h>
#include <GLES3/gl3.h>
#include <android/log.h>
#include <algorithm>
#include <atomic>
#include <cstdarg>
#include <cstdio>
#include <ctime>
#include <mutex>
#include <vector>
#include <mod/amlmod.h>
#include "imgui.h"
#include "backends/imgui_impl_opengl3.h"

#define OVERLAY_TAG "DamzSkinAnimUI"

namespace damz::ui {
namespace {

constexpr int kTouchRelease = 1;
constexpr int kTouchPush = 2;
constexpr int kTouchMove = 3;
constexpr int kTouchCancel = 4;
constexpr float kToggleHitWidth = 136.0f;
constexpr float kToggleHitHeight = 68.0f;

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
static bool g_loggedContextMismatch = false;
static void* g_originalTouchEvent = nullptr;
static EGLContext g_imguiEglContext = EGL_NO_CONTEXT;

static bool g_gameSymbolsResolved = false;
static uintptr_t g_gameLibBase = 0;
static volatile uint8_t* g_userPause = nullptr;
static volatile uint8_t* g_codePause = nullptr;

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
    char timestamp[32];
    std::strftime(timestamp, sizeof(timestamp), "%Y-%m-%d %H:%M:%S", &tmBuf);

    for (const char* path : kUiLogPaths) {
        FILE* file = std::fopen(path, "a");
        if (file) {
            std::fprintf(file, "[%s] %s\\n", timestamp, msg);
            std::fclose(file);
            break;
        }
    }
}

static void LogVisibilityTransition(bool visible, const char* reason) {
    if (visible == g_lastLoggedVisible && (visible || reason == g_lastHideReason)) {
        return;
    }
    g_lastLoggedVisible = visible;
    if (!visible) g_lastHideReason = reason;

    WriteUiLog("Overlay -> %s (reason=%s, playerSession=%d, userPause=%d, codePause=%d, touchHook=%d)",
               visible ? "VISIBLE" : "HIDDEN",
               reason ? reason : "ok",
               g_gameSessionActive.load(std::memory_order_relaxed) ? 1 : 0,
               g_userPause ? static_cast<int>(*g_userPause) : -1,
               g_codePause ? static_cast<int>(*g_codePause) : -1,
               g_touchHookInstalled ? 1 : 0);
}

static void ResolveGameStateSymbols() {
    if (g_gameSymbolsResolved || !aml) return;

    if (!g_gameLibBase) g_gameLibBase = aml->GetLib("libGTASA.so");
    if (!g_gameLibBase) return;

    g_userPause = reinterpret_cast<volatile uint8_t*>(
        aml->GetSym(g_gameLibBase, "_ZN6CTimer11m_UserPauseE"));
    g_codePause = reinterpret_cast<volatile uint8_t*>(
        aml->GetSym(g_gameLibBase, "_ZN6CTimer11m_CodePauseE"));
    g_gameSymbolsResolved = true;

    WriteUiLog("Game state symbols: base=0x%lx userPause=%p codePause=%p",
               static_cast<unsigned long>(g_gameLibBase),
               const_cast<const uint8_t*>(g_userPause),
               const_cast<const uint8_t*>(g_codePause));
}

static bool IsActivelyInGame() {
    if (!g_state) {
        LogVisibilityTransition(false, "ui_not_initialized");
        return false;
    }

    // The CGame::Process hook supplies the authoritative player-presence state.
    // This avoids guessing gameplay from a timer that may pause or stall on some devices.
    if (!g_gameSessionActive.load(std::memory_order_acquire)) {
        LogVisibilityTransition(false, "no_player");
        return false;
    }

    ResolveGameStateSymbols();

    // Keep the floating control off the pause menu / radar map.
    if (g_userPause && *g_userPause != 0) {
        LogVisibilityTransition(false, "user_pause");
        return false;
    }
    if (g_codePause && *g_codePause != 0) {
        LogVisibilityTransition(false, "code_pause");
        return false;
    }

    LogVisibilityTransition(true, "player_active");
    return true;
}

static void HookedAndTouchEvent(int type, int fingerId, int x, int y) {
    const bool active = g_isVisibleNow.load(std::memory_order_relaxed);

    if (active && g_imguiInitialized && fingerId == 0) {
        int action = -1;
        if (type == kTouchPush) {
            action = 0;
        } else if (type == kTouchRelease || type == kTouchCancel) {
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
                    g_touchQueue.push_back(QueuedTouch{action, fx, fy});
                }
            }

            if (action == 0) {
                const float scale = g_state ? std::clamp(g_state->uiScale, 0.85f, 1.20f) : 1.0f;
                const bool overButton =
                    g_state &&
                    fx >= g_state->toggleBtnX - 18.0f * scale &&
                    fx <= g_state->toggleBtnX + kToggleHitWidth * scale &&
                    fy >= g_state->toggleBtnY - 14.0f * scale &&
                    fy <= g_state->toggleBtnY + kToggleHitHeight * scale;
                const bool swallow = (g_state && g_state->menuOpen) ||
                                     g_wantCaptureMouse.load(std::memory_order_relaxed) ||
                                     overButton;
                g_capturedCurrentTouch.store(swallow, std::memory_order_relaxed);
                if (swallow) return;
            } else if (action == 2) {
                if (g_capturedCurrentTouch.load(std::memory_order_relaxed) ||
                    g_wantCaptureMouse.load(std::memory_order_relaxed)) {
                    return;
                }
            } else if (action == 1) {
                const bool wasCaptured =
                    g_capturedCurrentTouch.exchange(false, std::memory_order_relaxed);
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

    if (!g_gameLibBase) g_gameLibBase = aml->GetLib("libGTASA.so");
    if (!g_gameLibBase) return;

    const uintptr_t touchAddress =
        aml->GetSym(g_gameLibBase, "_Z14AND_TouchEventiiii");
    if (!touchAddress) {
        WriteUiLog("Touch hook skipped: AND_TouchEvent symbol was not found.");
        return;
    }

    if (aml->Hook(reinterpret_cast<void*>(touchAddress),
                  reinterpret_cast<void*>(&HookedAndTouchEvent),
                  &g_originalTouchEvent)) {
        g_touchHookInstalled = true;
        WriteUiLog("Touch hook installed at 0x%lx.",
                   static_cast<unsigned long>(touchAddress));
    } else {
        WriteUiLog("Touch hook installation failed at 0x%lx.",
                   static_cast<unsigned long>(touchAddress));
    }
}

static bool EnsureImGuiReady(int width, int height) {
    if (width <= 0 || height <= 0 || !g_state) return false;

    const EGLContext currentContext = eglGetCurrentContext();
    if (currentContext == EGL_NO_CONTEXT) return false;

    if (g_imguiInitialized) {
        if (currentContext != g_imguiEglContext) {
            if (!g_loggedContextMismatch) {
                WriteUiLog("Rendering skipped: EGL context changed; keeping ImGui bound to the game context.");
                g_loggedContextMismatch = true;
            }
            return false;
        }
        return true;
    }

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();

    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.LogFilename = nullptr;
    io.DisplaySize = ImVec2(static_cast<float>(width), static_cast<float>(height));
    io.ConfigFlags |= ImGuiConfigFlags_IsTouchScreen;
    io.FontGlobalScale = 1.15f * std::clamp(g_state->uiScale, 0.85f, 1.20f);

    ApplyMaterialFlatTheme(g_state->uiScale);

    if (!ImGui_ImplOpenGL3_Init("#version 300 es")) {
        WriteUiLog("ERROR: Dear ImGui OpenGL3 backend initialization failed.");
        ImGui::DestroyContext();
        return false;
    }

    g_imguiEglContext = currentContext;
    g_imguiInitialized = true;
    WriteUiLog("Dear ImGui 1.91.8 initialized on the active game EGL context (%dx%d).",
               width, height);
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
    for (const QueuedTouch& event : batch) {
        io.AddMousePosEvent(event.x, event.y);
        if (event.action == 0) {
            io.AddMouseButtonEvent(0, true);
        } else if (event.action == 1) {
            io.AddMouseButtonEvent(0, false);
        }
    }
}

} // namespace

void SetOverlayGameSessionActive(bool active) {
    const bool previous =
        g_gameSessionActive.exchange(active, std::memory_order_acq_rel);
    if (previous != active) {
        WriteUiLog("Local player session -> %s.", active ? "active" : "inactive");
    }
}

void InitializeOverlay(SkinAnimMenuState* state,
                       const SkinAnimMenuCallbacks* callbacks) {
    g_state = state;
    if (callbacks) g_callbacks = *callbacks;

    WriteUiLog("Initializing standard Dear ImGui overlay.");
    ResolveGameStateSymbols();
    TryInstallTouchHook();
}

void RenderOverlayFrame(int viewportWidth, int viewportHeight) {
    if (!g_state) return;

    const bool visible = IsActivelyInGame();
    const bool wasVisible =
        g_isVisibleNow.exchange(visible, std::memory_order_acq_rel);

    if (!visible) {
        g_wantCaptureMouse.store(false, std::memory_order_relaxed);
        g_capturedCurrentTouch.store(false, std::memory_order_relaxed);

        // Release any touch that was held when the map/pause screen appeared.
        if (wasVisible && g_imguiInitialized) {
            std::lock_guard<std::mutex> lock(g_touchMutex);
            if (g_touchQueue.size() < 64) {
                g_touchQueue.push_back(QueuedTouch{1, 0.0f, 0.0f});
            }
        }
        return;
    }

    if (!g_touchHookInstalled) TryInstallTouchHook();
    if (!EnsureImGuiReady(viewportWidth, viewportHeight)) return;

    ImGuiIO& io = ImGui::GetIO();
    io.DisplaySize = ImVec2(static_cast<float>(viewportWidth),
                            static_cast<float>(viewportHeight));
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
    if (!g_imguiInitialized ||
        !g_isVisibleNow.load(std::memory_order_relaxed)) {
        return false;
    }

    std::lock_guard<std::mutex> lock(g_touchMutex);
    if (g_touchQueue.size() < 64) {
        g_touchQueue.push_back(QueuedTouch{action, x, y});
    }
    return g_wantCaptureMouse.load(std::memory_order_relaxed);
}

void ShutdownOverlay() {
    if (!g_imguiInitialized) return;

    ImGui_ImplOpenGL3_Shutdown();
    ImGui::DestroyContext();
    g_imguiInitialized = false;
    g_imguiEglContext = EGL_NO_CONTEXT;
    g_isVisibleNow.store(false, std::memory_order_relaxed);
    g_wantCaptureMouse.store(false, std::memory_order_relaxed);
    g_capturedCurrentTouch.store(false, std::memory_order_relaxed);
}

} // namespace damz::ui
