#include <cassert>
#include <cstdint>

#include "imgui_shared.h"

namespace {
int g_received = 0;
int g_lastType = 0;
float g_lastX = -1.0f;
float g_lastY = -1.0f;

void OnFrame(void *, const ImGuiShared::Touch *events, uint32_t count, int32_t, int32_t, float) {
    g_received += static_cast<int>(count);
    if (count) {
        g_lastType = events[count - 1].type;
        g_lastX = events[count - 1].x;
        g_lastY = events[count - 1].y;
    }
}

void OnReset(void *) {}
}

int main() {
    ImGuiShared::Coordinator coordinator;
    const ImGuiShared::Client client{nullptr, OnFrame, OnReset};
    const auto handle = coordinator.Add(client);
    assert(handle != 0);

    const ImGuiShared::Rect rect{10.0f, 10.0f, 80.0f, 80.0f};
    coordinator.SetRects(handle, &rect, 1);

    // An unclaimed touch must still reach ImGui for item-level hit testing,
    // while remaining pass-through to the game.
    const bool consumedOutside = coordinator.ProcessTouch(2, 0, 150.0f, 160.0f, 0, 0);
    assert(!consumedOutside);
    coordinator.Frame(400, 800, 1.0f / 60.0f);
    assert(g_received == 1);
    assert(g_lastType == 2);
    assert(g_lastX == 150.0f && g_lastY == 160.0f);

    coordinator.ProcessTouch(1, 0, 150.0f, 160.0f, 0, 0);
    coordinator.Frame(400, 800, 1.0f / 60.0f);
    assert(g_received == 2);
    assert(g_lastType == 1);

    // A touch inside a registered window is captured and delivered exactly once.
    const bool consumedInside = coordinator.ProcessTouch(2, 0, 20.0f, 20.0f, 0, 0);
    assert(consumedInside);
    coordinator.Frame(400, 800, 1.0f / 60.0f);
    assert(g_received == 3);
    assert(g_lastType == 2 && g_lastX == 20.0f && g_lastY == 20.0f);

    coordinator.ProcessTouch(1, 0, 20.0f, 20.0f, 0, 0);
    coordinator.Frame(400, 800, 1.0f / 60.0f);
    assert(g_received == 4);
    coordinator.Remove(handle);
    return 0;
}
