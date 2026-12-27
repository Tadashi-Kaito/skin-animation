#include "SkinAnimMenu.h"

#include <algorithm>
#include <cstdio>
#include "imgui.h"
#include "imgui_internal.h"

namespace damz::ui {
namespace {

enum class MenuTab {
    Main = 0,
    CacheIfp = 1,
    Debug = 2
};

static MenuTab g_activeTab = MenuTab::Main;

static ImVec4 Hex(uint32_t rgb, float a = 1.0f) {
    return ImVec4(
        static_cast<float>((rgb >> 16) & 0xFF) / 255.0f,
        static_cast<float>((rgb >> 8) & 0xFF) / 255.0f,
        static_cast<float>(rgb & 0xFF) / 255.0f,
        a
    );
}

static ImU32 HexU32(uint32_t rgb, float a = 1.0f) {
    return ImGui::ColorConvertFloat4ToU32(Hex(rgb, a));
}

static void FormatBytes(uint64_t bytes, char* out, size_t outSize) {
    if (bytes >= 1024ULL * 1024ULL) {
        std::snprintf(out, outSize, "%.2f MB", static_cast<double>(bytes) / (1024.0 * 1024.0));
    } else if (bytes >= 1024ULL) {
        std::snprintf(out, outSize, "%.1f KB", static_cast<double>(bytes) / 1024.0);
    } else {
        std::snprintf(out, outSize, "%llu B", static_cast<unsigned long long>(bytes));
    }
}

// Modern pill toggle switch (Material 3 / mobile-friendly)
static bool ToggleSwitch(const char* label, bool* v, bool enabled = true) {
    ImGui::PushID(label);
    const float h = ImGui::GetFrameHeight() * 0.86f;
    const float w = h * 1.85f;
    const float radius = h * 0.5f;
    const float rowW = ImGui::GetContentRegionAvail().x;
    const float rowH = std::max(h + 8.0f, 34.0f);

    const ImVec2 pos = ImGui::GetCursorScreenPos();
    if (!enabled) ImGui::BeginDisabled();

    const bool clicked = ImGui::InvisibleButton("##sw", ImVec2(rowW, rowH));
    if (clicked && enabled) {
        *v = !(*v);
    }

    const bool hovered = ImGui::IsItemHovered();
    ImDrawList* dl = ImGui::GetWindowDrawList();

    // Label on the left
    const ImVec2 textSize = ImGui::CalcTextSize(label);
    const ImVec2 textPos(pos.x, pos.y + (rowH - textSize.y) * 0.5f);
    dl->AddText(textPos, enabled ? HexU32(0xE2E8F0) : HexU32(0x64748B), label);

    // Pill track on the right
    const float trackX = pos.x + rowW - w;
    const float trackY = pos.y + (rowH - h) * 0.5f;
    const ImVec2 trackMin(trackX, trackY);
    const ImVec2 trackMax(trackX + w, trackY + h);

    ImU32 trackCol = *v
        ? (hovered ? HexU32(0x5EEAD4) : HexU32(0x2DD4BF))
        : (hovered ? HexU32(0x3B4457) : HexU32(0x2B3140));
    if (!enabled) trackCol = HexU32(0x232834, 0.7f);

    dl->AddRectFilled(trackMin, trackMax, trackCol, radius);
    if (!*v) {
        dl->AddRect(trackMin, trackMax, HexU32(0x475569, 0.7f), radius, 0, 1.2f);
    }

    const float knobPad = 3.0f;
    const float knobR = radius - knobPad;
    const float knobX = *v ? (trackMax.x - radius) : (trackMin.x + radius);
    const float knobY = trackMin.y + radius;
    const ImU32 knobCol = *v ? HexU32(0x0B1F1C) : HexU32(0xCBD5E1);
    dl->AddCircleFilled(ImVec2(knobX, knobY), knobR, knobCol);

    if (!enabled) ImGui::EndDisabled();
    ImGui::PopID();
    return clicked;
}

static bool DrawActionButton(const char* label, const ImVec2& size, uint32_t bgHex, uint32_t hoverHex, uint32_t textHex = 0xF8FAFC) {
    ImGui::PushStyleColor(ImGuiCol_Button, Hex(bgHex, 0.94f));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, Hex(hoverHex, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, Hex(bgHex, 0.78f));
    ImGui::PushStyleColor(ImGuiCol_Text, Hex(textHex));
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 10.0f);
    const bool clicked = ImGui::Button(label, size);
    ImGui::PopStyleVar();
    ImGui::PopStyleColor(4);
    return clicked;
}

static void DrawFloatingToggle(SkinAnimMenuState& state) {
    ImGui::SetNextWindowPos(ImVec2(state.toggleBtnX, state.toggleBtnY), ImGuiCond_FirstUseEver);
    const ImGuiWindowFlags flags =
        ImGuiWindowFlags_NoDecoration |
        ImGuiWindowFlags_AlwaysAutoResize |
        ImGuiWindowFlags_NoSavedSettings |
        ImGuiWindowFlags_NoFocusOnAppearing |
        ImGuiWindowFlags_NoBackground |
        ImGuiWindowFlags_NoNav;

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(2.0f, 2.0f));
    if (ImGui::Begin("##DamzSkinAnimToggle", nullptr, flags)) {
        const float h = 44.0f * state.uiScale;
        const float w = (state.menuOpen ? 108.0f : 98.0f) * state.uiScale;
        const ImVec2 pos = ImGui::GetCursorScreenPos();

        const bool clicked = ImGui::InvisibleButton("##pill", ImVec2(w, h));
        if (clicked) {
            state.menuOpen = !state.menuOpen;
        }

        // Allow dragging the pill smoothly while moving finger
        if (ImGui::IsItemActive() && ImGui::IsMouseDragging(0, 6.0f)) {
            const ImVec2 delta = ImGui::GetIO().MouseDelta;
            const ImVec2 curWin = ImGui::GetWindowPos();
            ImGui::SetWindowPos(ImVec2(curWin.x + delta.x, curWin.y + delta.y));
        }

        const bool hovered = ImGui::IsItemHovered();
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const float r = h * 0.5f;

        // Soft drop shadow
        dl->AddRectFilled(ImVec2(pos.x, pos.y + 3.0f), ImVec2(pos.x + w, pos.y + h + 3.0f),
                          HexU32(0x000000, 0.35f), r);
        // Pill background
        const ImU32 bg = state.menuOpen
            ? HexU32(0x2DD4BF, 0.96f)
            : (hovered ? HexU32(0x252A36, 0.96f) : HexU32(0x161922, 0.90f));
        dl->AddRectFilled(pos, ImVec2(pos.x + w, pos.y + h), bg, r);
        dl->AddRect(pos, ImVec2(pos.x + w, pos.y + h),
                    state.menuOpen ? HexU32(0x99F6E4, 0.8f) : HexU32(0x334155, 0.9f),
                    r, 0, 1.4f);

        // Live status indicator dot
        const ImU32 dotCol = state.menuOpen
            ? HexU32(0x0B1F1C)
            : (state.customActive ? HexU32(0x2DD4BF) : HexU32(0x94A3B8));
        dl->AddCircleFilled(ImVec2(pos.x + 20.0f * state.uiScale, pos.y + h * 0.5f),
                            5.0f * state.uiScale, dotCol);

        // Crisp label
        const char* label = state.menuOpen ? "Tutup" : "Anim";
        const ImVec2 ts = ImGui::CalcTextSize(label);
        const ImVec2 tp(pos.x + 34.0f * state.uiScale + ((w - 44.0f * state.uiScale - ts.x) * 0.5f),
                        pos.y + (h - ts.y) * 0.5f);
        dl->AddText(tp, state.menuOpen ? HexU32(0x0B1F1C) : HexU32(0xF8FAFC), label);

        const ImVec2 winPos = ImGui::GetWindowPos();
        state.toggleBtnX = winPos.x;
        state.toggleBtnY = winPos.y;
    }
    ImGui::End();
    ImGui::PopStyleVar();
}

static void DrawHeader(SkinAnimMenuState& state) {
    const float w = ImGui::GetContentRegionAvail().x;
    const float h = 48.0f * state.uiScale;
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    ImDrawList* dl = ImGui::GetWindowDrawList();

    // Title
    dl->AddText(ImVec2(pos.x, pos.y + 2.0f), HexU32(0xF8FAFC), "DamzSkinAnimation");

    // Subtitle with model info
    char sub[96] = {};
    if (state.customActive && !state.activePrivateBlock.empty()) {
        std::snprintf(sub, sizeof(sub), "%s (ID %d)  •  %s",
                      state.activeModelName.c_str(), state.activeModelIndex,
                      state.activePrivateBlock.c_str());
    } else {
        std::snprintf(sub, sizeof(sub), "%s (ID %d)  •  Vanilla",
                      state.activeModelName.c_str(), state.activeModelIndex);
    }
    dl->AddText(ImVec2(pos.x, pos.y + 24.0f * state.uiScale), HexU32(0x94A3B8), sub);

    // Status badge pill
    const char* badge = state.customActive ? "AKTIF" : "STANDBY";
    const ImVec2 bts = ImGui::CalcTextSize(badge);
    const float bw = bts.x + 20.0f;
    const float bh = bts.y + 8.0f;
    const float closeSz = 36.0f * state.uiScale;
    const float badgeX = pos.x + w - closeSz - 10.0f - bw;
    const float badgeY = pos.y + (h - bh) * 0.5f;
    dl->AddRectFilled(ImVec2(badgeX, badgeY), ImVec2(badgeX + bw, badgeY + bh),
                      state.customActive ? HexU32(0x0D9488, 0.30f) : HexU32(0x334155, 0.65f), bh * 0.5f);
    dl->AddRect(ImVec2(badgeX, badgeY), ImVec2(badgeX + bw, badgeY + bh),
                state.customActive ? HexU32(0x2DD4BF, 0.75f) : HexU32(0x475569, 0.65f), bh * 0.5f, 0, 1.0f);
    dl->AddText(ImVec2(badgeX + 10.0f, badgeY + 4.0f),
                state.customActive ? HexU32(0x5EEAD4) : HexU32(0xCBD5E1), badge);

    // Close button on the right
    ImGui::SetCursorScreenPos(ImVec2(pos.x + w - closeSz, pos.y + (h - closeSz) * 0.5f));
    if (DrawActionButton("X", ImVec2(closeSz, closeSz), 0x252A36, 0xEF4444, 0xF8FAFC)) {
        state.menuOpen = false;
    }

    ImGui::SetCursorScreenPos(ImVec2(pos.x, pos.y + h + 6.0f));
}

static void DrawSegmentedNav(float uiScale) {
    const float gap = 8.0f;
    const float totalW = ImGui::GetContentRegionAvail().x;
    const float btnW = (totalW - gap * 2.0f) / 3.0f;
    const float btnH = 38.0f * uiScale;

    auto tabBtn = [&](const char* label, MenuTab tab) {
        const bool active = (g_activeTab == tab);
        if (DrawActionButton(label, ImVec2(btnW, btnH),
                             active ? 0x2DD4BF : 0x1E232E,
                             active ? 0x5EEAD4 : 0x2B3140,
                             active ? 0x0B1F1C : 0xCBD5E1)) {
            g_activeTab = tab;
        }
    };

    tabBtn("Utama", MenuTab::Main);
    ImGui::SameLine(0.0f, gap);
    tabBtn("Cache & IFP", MenuTab::CacheIfp);
    ImGui::SameLine(0.0f, gap);
    tabBtn("Debug", MenuTab::Debug);
    ImGui::Spacing();
}

static void DrawMainTab(SkinAnimMenuState& state, const SkinAnimMenuCallbacks& callbacks) {
    ImGui::PushStyleColor(ImGuiCol_ChildBg, Hex(0x1C2029));
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 12.0f);
    ImGui::BeginChild("##MainMasterCard", ImVec2(0.0f, 64.0f * state.uiScale), true);
    if (ToggleSwitch("Aktifkan Custom Anim", &state.masterEnabled, true) && callbacks.onSettingsChanged) {
        callbacks.onSettingsChanged();
    }
    ImGui::EndChild();
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();

    ImGui::Spacing();

    ImGui::PushStyleColor(ImGuiCol_ChildBg, Hex(0x1C2029));
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 12.0f);
    ImGui::BeginChild("##FilterCard", ImVec2(0.0f, 0.0f), true);
    ImGui::TextColored(Hex(0x94A3B8), "FILTER GERAKAN");
    ImGui::Spacing();

    const bool on = state.masterEnabled;
    if (ToggleSwitch("Walk   (Jalan)", &state.redirectWalk, on) && callbacks.onSettingsChanged) {
        callbacks.onSettingsChanged();
    }
    if (ToggleSwitch("Run    (Lari)", &state.redirectRun, on) && callbacks.onSettingsChanged) {
        callbacks.onSettingsChanged();
    }
    if (ToggleSwitch("Sprint (Lari Cepat)", &state.redirectSprint, on) && callbacks.onSettingsChanged) {
        callbacks.onSettingsChanged();
    }
    if (ToggleSwitch("Idle   (Diam)", &state.redirectIdle, on) && callbacks.onSettingsChanged) {
        callbacks.onSettingsChanged();
    }

    ImGui::EndChild();
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();
}

static void DrawCacheIfpTab(SkinAnimMenuState& state, const SkinAnimMenuCallbacks& callbacks) {
    char sizeBuf[32] = {};
    FormatBytes(state.cacheTotalBytes, sizeBuf, sizeof(sizeBuf));

    ImGui::PushStyleColor(ImGuiCol_ChildBg, Hex(0x1C2029));
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 12.0f);
    ImGui::BeginChild("##CacheTopCard", ImVec2(0.0f, 0.0f), true);

    ImGui::TextColored(Hex(0x94A3B8), "CACHE TERSEMBUNYI (.prepared/)");
    ImGui::Text("%u file  •  %s", state.cacheFileCount, sizeBuf);
    ToggleSwitch("Auto-hapus setelah load", &state.autoDeletePreparedAfterLoad, true);
    ImGui::Spacing();

    const float gap = 8.0f;
    const float btnW = (ImGui::GetContentRegionAvail().x - gap) * 0.5f;
    const float btnH = 40.0f * state.uiScale;
    if (DrawActionButton("Force Reload", ImVec2(btnW, btnH), 0x2B3140, 0x3B4457) && callbacks.onForceReload) {
        callbacks.onForceReload();
    }
    ImGui::SameLine(0.0f, gap);
    if (DrawActionButton("Clear Cache", ImVec2(btnW, btnH), 0xEF4444, 0xF87171) && callbacks.onClearCache) {
        callbacks.onClearCache();
    }

    if (!state.lastStatusMessage.empty()) {
        ImGui::Spacing();
        ImGui::TextColored(Hex(0x5EEAD4), "%s", state.lastStatusMessage.c_str());
    }

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();

    ImGui::TextColored(Hex(0x94A3B8), "DAFTAR IFP (%zu)", state.detectedIfpFiles.size());
    if (DrawActionButton("Rescan Animations/", ImVec2(-1.0f, 38.0f * state.uiScale), 0x252A36, 0x2DD4BF, 0xF8FAFC) &&
        callbacks.onRescanIfps) {
        callbacks.onRescanIfps();
    }
    ImGui::Spacing();

    if (state.detectedIfpFiles.empty()) {
        ImGui::TextDisabled("Belum ada file .ifp ditemukan.");
    } else {
        for (const std::string& name : state.detectedIfpFiles) {
            ImGui::BulletText("%s", name.c_str());
        }
    }

    ImGui::EndChild();
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();
}

static void DrawColoredPoolBar(const char* label, int32_t used, int32_t limit, float height) {
    const float ratio = (limit > 0)
        ? std::clamp(static_cast<float>(used) / static_cast<float>(limit), 0.0f, 1.0f)
        : 0.0f;
    const uint32_t fillHex = (ratio >= 0.90f) ? 0xEF4444 : ((ratio >= 0.72f) ? 0xF59E0B : 0x2DD4BF);

    char overlay[64] = {};
    std::snprintf(overlay, sizeof(overlay), "%s  %d / %d (%.0f%%)", label, used, limit, ratio * 100.0f);

    ImGui::PushStyleColor(ImGuiCol_PlotHistogram, Hex(fillHex));
    ImGui::PushStyleColor(ImGuiCol_FrameBg, Hex(0x252A36));
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 8.0f);
    ImGui::ProgressBar(ratio, ImVec2(-1.0f, height), overlay);
    ImGui::PopStyleVar();
    ImGui::PopStyleColor(2);
}

static void DrawMemoryDebugTab(SkinAnimMenuState& state, const SkinAnimMenuCallbacks& callbacks) {
    ImGui::PushStyleColor(ImGuiCol_ChildBg, Hex(0x1C2029));
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 12.0f);
    ImGui::BeginChild("##DebugCard", ImVec2(0.0f, 0.0f), true);

    ImGui::TextColored(Hex(0x94A3B8), "POOL ANIMASI GAME");
    ImGui::Spacing();
    DrawColoredPoolBar("Blocks", state.poolBlocksUsed, state.poolBlocksLimit, 28.0f * state.uiScale);
    ImGui::Spacing();
    DrawColoredPoolBar("Anims ", state.poolAnimsUsed, state.poolAnimsLimit, 28.0f * state.uiScale);

    ImGui::Spacing();
    ImGui::SliderInt("Delay Unload", &state.unloadDelayFrames, 60, 600, "%d frame");
    ImGui::TextColored(Hex(0x94A3B8), "Slot: %d  •  bLoaded=%u  •  usRefs=%u",
                       state.activeBlockIndex,
                       static_cast<unsigned>(state.probeLoaded),
                       static_cast<unsigned>(state.probeRefs));

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();

    ImGui::TextColored(Hex(0x94A3B8), "DIAGNOSTIK REDIRECT");
    ImGui::Text("group=%d | animId=%d | flags=0x%X | tpl=%d | tag=%d",
                state.lastRedirectGroup,
                state.lastRedirectAnimId,
                static_cast<unsigned>(state.lastRedirectFlags),
                state.lastRedirectTplOk ? 1 : 0,
                state.lastRedirectTagged ? 1 : 0);

    ToggleSwitch("Verbose Logging", &state.verboseLogging, true);
    ImGui::Spacing();

    const float gap = 8.0f;
    const float halfW = (ImGui::GetContentRegionAvail().x - gap) * 0.5f;
    const float btnH = 38.0f * state.uiScale;
    if (DrawActionButton("Clear Log", ImVec2(halfW, btnH), 0x2B3140, 0x3B4457) && callbacks.onClearLog) {
        callbacks.onClearLog();
    }
    ImGui::SameLine(0.0f, gap);
    if (DrawActionButton("Save Config", ImVec2(halfW, btnH), 0x2DD4BF, 0x5EEAD4, 0x0B1F1C) && callbacks.onSaveConfig) {
        callbacks.onSaveConfig();
    }

    ImGui::EndChild();
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();
}

} // namespace

void ApplyMaterialFlatTheme(float uiScale) {
    ImGuiStyle& style = ImGui::GetStyle();
    style.WindowPadding = ImVec2(14.0f, 14.0f);
    style.FramePadding = ImVec2(12.0f, 8.0f);
    style.ItemSpacing = ImVec2(10.0f, 8.0f);
    style.ItemInnerSpacing = ImVec2(8.0f, 6.0f);
    style.ScrollbarSize = 14.0f;
    style.GrabMinSize = 18.0f;

    style.WindowBorderSize = 1.0f;
    style.ChildBorderSize = 1.0f;
    style.PopupBorderSize = 1.0f;
    style.FrameBorderSize = 0.0f;

    style.WindowRounding = 16.0f;
    style.ChildRounding = 12.0f;
    style.FrameRounding = 8.0f;
    style.PopupRounding = 12.0f;
    style.ScrollbarRounding = 8.0f;
    style.GrabRounding = 8.0f;

    ImVec4* c = style.Colors;
    c[ImGuiCol_Text] = Hex(0xF1F5F9);
    c[ImGuiCol_TextDisabled] = Hex(0x64748B);
    c[ImGuiCol_WindowBg] = Hex(0x12141A, 0.94f);
    c[ImGuiCol_ChildBg] = Hex(0x1C2029, 1.00f);
    c[ImGuiCol_PopupBg] = Hex(0x181B23, 0.98f);
    c[ImGuiCol_Border] = Hex(0x2B3140, 0.85f);
    c[ImGuiCol_BorderShadow] = ImVec4(0.0f, 0.0f, 0.0f, 0.0f);

    c[ImGuiCol_FrameBg] = Hex(0x252A36, 1.00f);
    c[ImGuiCol_FrameBgHovered] = Hex(0x313847, 1.00f);
    c[ImGuiCol_FrameBgActive] = Hex(0x3B4457, 1.00f);

    c[ImGuiCol_ScrollbarBg] = Hex(0x12141A, 0.35f);
    c[ImGuiCol_ScrollbarGrab] = Hex(0x3B4457, 0.90f);
    c[ImGuiCol_ScrollbarGrabHovered] = Hex(0x475569, 1.00f);
    c[ImGuiCol_ScrollbarGrabActive] = Hex(0x2DD4BF, 1.00f);

    c[ImGuiCol_CheckMark] = Hex(0x2DD4BF);
    c[ImGuiCol_SliderGrab] = Hex(0x2DD4BF);
    c[ImGuiCol_SliderGrabActive] = Hex(0x5EEAD4);
    c[ImGuiCol_PlotHistogram] = Hex(0x2DD4BF);
    c[ImGuiCol_Separator] = Hex(0x2B3140, 0.90f);

    if (uiScale > 0.5f && uiScale <= 2.5f) {
        style.ScaleAllSizes(uiScale);
    }
}

void DrawSkinAnimMenu(SkinAnimMenuState& state, const SkinAnimMenuCallbacks& callbacks) {
    DrawFloatingToggle(state);
    if (!state.menuOpen) return;

    const ImVec2 display = ImGui::GetIO().DisplaySize;
    const float winW = std::min(display.x * 0.86f, 520.0f * state.uiScale);
    const float winH = std::min(display.y * 0.82f, 440.0f * state.uiScale);

    ImGui::SetNextWindowSize(ImVec2(winW, winH), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowPos(ImVec2((display.x - winW) * 0.5f, (display.y - winH) * 0.5f),
                            ImGuiCond_FirstUseEver);

    const ImGuiWindowFlags winFlags =
        ImGuiWindowFlags_NoTitleBar |
        ImGuiWindowFlags_NoCollapse |
        ImGuiWindowFlags_NoSavedSettings;

    if (ImGui::Begin("##DamzSkinAnimWindow", &state.menuOpen, winFlags)) {
        DrawHeader(state);
        DrawSegmentedNav(state.uiScale);

        switch (g_activeTab) {
            case MenuTab::Main:
                DrawMainTab(state, callbacks);
                break;
            case MenuTab::CacheIfp:
                DrawCacheIfpTab(state, callbacks);
                break;
            case MenuTab::Debug:
                DrawMemoryDebugTab(state, callbacks);
                break;
        }
    }
    ImGui::End();
}

} // namespace damz::ui
