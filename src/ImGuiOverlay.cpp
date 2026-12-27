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

// GTA SA Android AND_TouchEvent constants
constexpr int kTouchRelease = 1;
constexpr int kTouchPush    = 2;
constexpr int kTouchMove    = 3;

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

static std::mutex g_touchMutex;
static std::vector<QueuedTouch> g_touchQueue;
static std::atomic<bool> g_wantCaptureMouse { false };
static std::atomic<bool> g_capturedCurrentTouch { false };
static std::atomic<int> g_viewportW { 0 };
static std::atomic<int> g_viewportH { 0 };

// Cached last button hit-rect (screen pixels) so the very first tap registers cleanly
static std::atomic<float> g_lastTouchX { 0.0f };
static std::atomic<float> g_lastTouchY { 0.0f };

static void HookedAndTouchEvent(int type, int fingerId, int x, int y) {
    const bool inGame = (g_state != nullptr && g_state->activeModelIndex >= 0);

    if (inGame && g_imguiInitialized && fingerId == 0) {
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
            g_lastTouchX.store(fx, std::memory_order_relaxed);
            g_lastTouchY.store(fy, std::memory_order_relaxed);

            {
                std::lock_guard<std::mutex> lock(g_touchMutex);
                if (g_touchQueue.size() < 64) {
                    g_touchQueue.push_back(QueuedTouch{ action, fx, fy });
                }
            }

            if (action == 0) {
                const bool overToggle =
                    (fx >= g_state->toggleBtnX - 16.0f &&
                     fx <= g_state->toggleBtnX + 160.0f * g_state->uiScale &&
                     fy >= g_state->toggleBtnY - 16.0f &&
                     fy <= g_state->toggleBtnY + 80.0f * g_state->uiScale);
                const bool swallow = g_state->menuOpen || g_wantCaptureMouse.load(std::memory_order_relaxed) || overToggle;
                g_capturedCurrentTouch.store(swallow, std::memory_order_relaxed);
                if (swallow) {
                    return;
                }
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
    if (!gameLib) {
        __android_log_print(ANDROID_LOG_WARN, OVERLAY_TAG,
                            "Touch hook skipped: libGTASA.so handle not ready.");
        return;
    }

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
    } else {
        __android_log_print(ANDROID_LOG_WARN, OVERLAY_TAG,
                            "Touch hook failed on AND_TouchEvent at 0x%lx.",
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
    io.FontGlobalScale = 1.6f * g_state->uiScale;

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
    TryInstallTouchHook();
}

void RenderOverlayFrame(int viewportWidth, int viewportHeight) {
    if (!g_state) return;

    // Hide completely on the main menu (only active once in-game player model is detected).
    if (g_state->activeModelIndex < 0) {
        g_wantCaptureMouse.store(false, std::memory_order_relaxed);
        g_capturedCurrentTouch.store(false, std::memory_order_relaxed);
        return;
    }

    if (!g_touchHookInstalled) {
        TryInstallTouchHook();
    }

    if (!EnsureImGuiReady(viewportWidth, viewportHeight)) return;

    g_viewportW.store(viewportWidth, std::memory_order_relaxed);
    g_viewportH.store(viewportHeight, std::memory_order_relaxed);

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
    if (!g_imguiInitialized || !g_state || g_state->activeModelIndex < 0) return false;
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
    g_wantCaptureMouse.store(false, std::memory_order_relaxed);
    g_capturedCurrentTouch.store(false, std::memory_order_relaxed);
}

} // namespace damz::ui
