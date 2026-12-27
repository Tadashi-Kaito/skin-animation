#include "SkinAnimMenu.h"

#include "imgui.h"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace damz::ui {
namespace {

// Palette inspired by sleek obsidian client UI (deep charcoal + indigo-violet glow)
const ImVec4 kColBg          = ImVec4(0.063f, 0.067f, 0.086f, 0.96f); // #101116
const ImVec4 kColRow         = ImVec4(0.094f, 0.102f, 0.129f, 1.00f); // #181A21
const ImVec4 kColRowHover    = ImVec4(0.118f, 0.125f, 0.165f, 1.00f); // #1E202A
const ImVec4 kColPillBg      = ImVec4(0.122f, 0.133f, 0.173f, 1.00f); // #1F222C
const ImVec4 kColBadgeBg     = ImVec4(0.071f, 0.078f, 0.106f, 1.00f); // #12141B
const ImVec4 kColBorder      = ImVec4(0.153f, 0.165f, 0.212f, 1.00f); // #272A36
const ImVec4 kColAccent      = ImVec4(0.376f, 0.384f, 0.965f, 1.00f); // #6062F6
const ImVec4 kColAccentLight = ImVec4(0.494f, 0.451f, 0.980f, 1.00f); // #7E73FA
const ImVec4 kColTextPrimary = ImVec4(0.953f, 0.957f, 0.965f, 1.00f); // #F3F4F6
const ImVec4 kColTextMuted   = ImVec4(0.494f, 0.522f, 0.588f, 1.00f); // #7E8596
const ImVec4 kColTextChip    = ImVec4(0.722f, 0.741f, 0.816f, 1.00f); // #B8BDD0
const ImVec4 kColDangerBg    = ImVec4(0.200f, 0.090f, 0.118f, 1.00f); // #33171E
const ImVec4 kColDanger      = ImVec4(0.937f, 0.267f, 0.267f, 1.00f); // #EF4444
const ImVec4 kColAmber       = ImVec4(0.961f, 0.620f, 0.043f, 1.00f); // #F59E0B

static int g_activeTab = 0;       // 0 = Modules, 1 = Cache, 2 = Debug
static int g_moduleFilter = 0;    // 0 = All, 1 = Core, 2 = Locomotion

static ImU32 U32(const ImVec4& c, float alphaMul = 1.0f) {
    return ImGui::ColorConvertFloat4ToU32(ImVec4(c.x, c.y, c.z, c.w * alphaMul));
}

static std::string FormatBytes(uint64_t bytes) {
    char buf[48];
    if (bytes < 1024ULL) {
        std::snprintf(buf, sizeof(buf), "%llu B", static_cast<unsigned long long>(bytes));
    } else if (bytes < 1024ULL * 1024ULL) {
        std::snprintf(buf, sizeof(buf), "%.1f KB", static_cast<double>(bytes) / 1024.0);
    } else {
        std::snprintf(buf, sizeof(buf), "%.2f MB", static_cast<double>(bytes) / (1024.0 * 1024.0));
    }
    return buf;
}

// Draws a glowing indigo-violet pill toggle switch matching the reference UI.
static bool DrawGraveToggle(ImDrawList* dl, const char* id, bool* v, const ImVec2& pos, float scale) {
    const float w = 48.0f * scale;
    const float h = 25.0f * scale;
    const float r = h * 0.5f;

    ImGui::SetCursorScreenPos(pos);
    ImGui::InvisibleButton(id, ImVec2(w + 10.0f * scale, h + 10.0f * scale));
    const bool clicked = ImGui::IsItemClicked();
    if (clicked) {
        *v = !*v;
    }
    const bool hovered = ImGui::IsItemHovered();

    const ImVec2 p0(pos.x + 5.0f * scale, pos.y + 5.0f * scale);
    const ImVec2 p1(p0.x + w, p0.y + h);

    if (*v) {
        // Soft indigo outer glow
        dl->AddRectFilled(ImVec2(p0.x - 2.0f, p0.y - 2.0f), ImVec2(p1.x + 2.0f, p1.y + 2.0f),
                          U32(kColAccent, hovered ? 0.34f : 0.22f), r + 2.0f);
        dl->AddRectFilledMultiColor(p0, p1,
                                    U32(kColAccent), U32(kColAccentLight),
                                    U32(kColAccentLight), U32(kColAccent));
        // Rounded mask corners using clean pill overlay when hovered
        dl->AddRectFilled(p0, p1, U32(hovered ? kColAccentLight : kColAccent), r);
    } else {
        dl->AddRectFilled(p0, p1, U32(hovered ? ImVec4(0.18f, 0.20f, 0.25f, 1.0f) : ImVec4(0.133f, 0.145f, 0.188f, 1.0f)), r);
        dl->AddRect(p0, p1, U32(kColBorder), r, 0, 1.0f);
    }

    const float pad = 3.2f * scale;
    const float thumbR = r - pad;
    const float thumbX = *v ? (p1.x - r) : (p0.x + r);
    const ImVec2 thumbCenter(thumbX, p0.y + r);

    if (*v) {
        dl->AddCircleFilled(thumbCenter, thumbR, IM_COL32(255, 255, 255, 255));
    } else {
        dl->AddCircleFilled(thumbCenter, thumbR, IM_COL32(62, 68, 86, 255));
    }
    return clicked;
}

static bool DrawModuleRow(const char* id,
                          const char* title,
                          const char* detail,
                          const char* chipText,
                          bool* toggleValue,
                          float scale) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float rowW = ImGui::GetContentRegionAvail().x;
    const float rowH = 54.0f * scale;
    const float radius = 11.0f * scale;
    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    const ImVec2 p1(p0.x + rowW, p0.y + rowH);

    const bool active = (toggleValue != nullptr) ? *toggleValue : false;
    const bool hovered = ImGui::IsMouseHoveringRect(p0, p1);

    // Row card background + subtle border
    dl->AddRectFilled(p0, p1, U32(hovered ? kColRowHover : kColRow), radius);
    dl->AddRect(p0, p1, U32(active ? ImVec4(0.22f, 0.23f, 0.34f, 1.0f) : kColBorder), radius, 0, 1.0f);

    // Left circular info/status icon ring
    const float iconR = 10.5f * scale;
    const ImVec2 iconC(p0.x + 22.0f * scale, p0.y + rowH * 0.5f);
    dl->AddCircle(iconC, iconR, U32(active ? kColAccentLight : kColTextMuted, active ? 0.90f : 0.65f), 20, 1.35f * scale);
    const ImVec2 qSz = ImGui::CalcTextSize("?");
    dl->AddText(ImVec2(iconC.x - qSz.x * 0.5f, iconC.y - qSz.y * 0.5f - 1.0f),
                U32(active ? kColAccentLight : kColTextMuted, active ? 0.95f : 0.75f), "?");

    // Title text
    const float textX = p0.x + 44.0f * scale;
    const float titleY = p0.y + (rowH - ImGui::GetFontSize()) * 0.5f;
    dl->AddText(ImVec2(textX, titleY),
                U32(active ? kColTextPrimary : ImVec4(0.68f, 0.71f, 0.77f, 1.0f)),
                title);

    // Inline metadata text next to title (matches screenshot layout)
    const float titleW = ImGui::CalcTextSize(title).x;
    float detailX = textX + std::max(titleW + 18.0f * scale, 150.0f * scale);
    const float toggleReserve = (toggleValue != nullptr) ? (76.0f * scale) : (16.0f * scale);
    float chipW = 0.0f;
    if (chipText && chipText[0] != '\0') {
        chipW = ImGui::CalcTextSize(chipText).x + 22.0f * scale;
    }
    const float maxDetailRight = p1.x - toggleReserve - chipW - 14.0f * scale;

    if (detail && detail[0] != '\0' && detailX + 40.0f * scale < maxDetailRight) {
        dl->PushClipRect(ImVec2(detailX, p0.y), ImVec2(maxDetailRight, p1.y), true);
        dl->AddText(ImVec2(detailX, titleY), U32(kColTextMuted), detail);
        dl->PopClipRect();
    }

    // Badge chip pill on the right (like "Mouse5 +2" / "RShift" in screenshot)
    if (chipText && chipText[0] != '\0') {
        const float chipH = 26.0f * scale;
        const ImVec2 c1(p1.x - toggleReserve - 10.0f * scale, p0.y + (rowH + chipH) * 0.5f);
        const ImVec2 c0(c1.x - chipW, c1.y - chipH);
        dl->AddRectFilled(c0, c1, U32(kColBadgeBg), 7.0f * scale);
        dl->AddRect(c0, c1, U32(kColBorder), 7.0f * scale, 0, 1.0f);
        const ImVec2 tSz = ImGui::CalcTextSize(chipText);
        dl->AddText(ImVec2(c0.x + (chipW - tSz.x) * 0.5f, c0.y + (chipH - tSz.y) * 0.5f),
                    U32(kColTextChip), chipText);
    }

    bool changed = false;
    if (toggleValue != nullptr) {
        const ImVec2 tPos(p1.x - 63.0f * scale, p0.y + (rowH - 35.0f * scale) * 0.5f);
        changed = DrawGraveToggle(dl, id, toggleValue, tPos, scale);
    }

    ImGui::SetCursorScreenPos(ImVec2(p0.x, p1.y + 8.0f * scale));
    return changed;
}

static void DrawActionRow(const char* id,
                          const char* title,
                          const char* detail,
                          const char* btnLabel,
                          bool danger,
                          const std::function<void()>& onClick,
                          float scale) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float rowW = ImGui::GetContentRegionAvail().x;
    const float rowH = 54.0f * scale;
    const float radius = 11.0f * scale;
    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    const ImVec2 p1(p0.x + rowW, p0.y + rowH);

    dl->AddRectFilled(p0, p1, U32(kColRow), radius);
    dl->AddRect(p0, p1, U32(kColBorder), radius, 0, 1.0f);

    const float textX = p0.x + 18.0f * scale;
    const float titleY = p0.y + (rowH - ImGui::GetFontSize()) * 0.5f;
    dl->AddText(ImVec2(textX, titleY), U32(kColTextPrimary), title);

    const float btnW = std::max(ImGui::CalcTextSize(btnLabel).x + 28.0f * scale, 108.0f * scale);
    const float btnH = 32.0f * scale;
    const float detailX = textX + std::max(ImGui::CalcTextSize(title).x + 18.0f * scale, 145.0f * scale);
    const float maxDetailRight = p1.x - btnW - 22.0f * scale;
    if (detail && detail[0] != '\0' && detailX + 30.0f * scale < maxDetailRight) {
        dl->PushClipRect(ImVec2(detailX, p0.y), ImVec2(maxDetailRight, p1.y), true);
        dl->AddText(ImVec2(detailX, titleY), U32(kColTextMuted), detail);
        dl->PopClipRect();
    }

    ImGui::SetCursorScreenPos(ImVec2(p1.x - btnW - 12.0f * scale, p0.y + (rowH - btnH) * 0.5f));
    ImGui::PushStyleColor(ImGuiCol_Button, danger ? kColDangerBg : kColPillBg);
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, danger ? ImVec4(0.32f, 0.11f, 0.15f, 1.0f) : kColRowHover);
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, danger ? kColDanger : kColAccent);
    ImGui::PushStyleColor(ImGuiCol_Text, danger ? kColDanger : kColTextPrimary);
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 8.0f * scale);
    ImGui::PushID(id);
    if (ImGui::Button(btnLabel, ImVec2(btnW, btnH)) && onClick) {
        onClick();
    }
    ImGui::PopID();
    ImGui::PopStyleVar();
    ImGui::PopStyleColor(4);

    ImGui::SetCursorScreenPos(ImVec2(p0.x, p1.y + 8.0f * scale));
}

static bool DrawPillNavButton(const char* label, bool selected, float scale, bool primary) {
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, primary ? 9.0f * scale : 7.0f * scale);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(14.0f * scale, (primary ? 7.0f : 5.0f) * scale));
    ImGui::PushStyleColor(ImGuiCol_Button,
                          selected ? (primary ? kColPillBg : ImVec4(0.145f, 0.157f, 0.208f, 1.0f))
                                   : ImVec4(0, 0, 0, 0));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, kColRowHover);
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, kColPillBg);
    ImGui::PushStyleColor(ImGuiCol_Text, selected ? kColTextPrimary : kColTextMuted);
    const bool pressed = ImGui::Button(label);
    ImGui::PopStyleColor(4);
    ImGui::PopStyleVar(2);
    return pressed;
}

static void DrawPoolBarRow(const char* label, int32_t used, int32_t limit, float scale) {
    const float safeLimit = static_cast<float>(limit > 0 ? limit : 1);
    const float ratio = std::clamp(static_cast<float>(used) / safeLimit, 0.0f, 1.0f);
    ImVec4 barCol = kColAccentLight;
    if (ratio >= 0.90f) barCol = kColDanger;
    else if (ratio >= 0.72f) barCol = kColAmber;

    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float rowW = ImGui::GetContentRegionAvail().x;
    const float rowH = 50.0f * scale;
    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    const ImVec2 p1(p0.x + rowW, p0.y + rowH);
    dl->AddRectFilled(p0, p1, U32(kColRow), 11.0f * scale);
    dl->AddRect(p0, p1, U32(kColBorder), 11.0f * scale, 0, 1.0f);

    char statBuf[64];
    std::snprintf(statBuf, sizeof(statBuf), "%d / %d (%.0f%%)", used, limit, ratio * 100.0f);
    dl->AddText(ImVec2(p0.x + 16.0f * scale, p0.y + 8.0f * scale), U32(kColTextPrimary), label);
    const ImVec2 sSz = ImGui::CalcTextSize(statBuf);
    dl->AddText(ImVec2(p1.x - sSz.x - 16.0f * scale, p0.y + 8.0f * scale), U32(kColTextChip), statBuf);

    const ImVec2 b0(p0.x + 16.0f * scale, p1.y - 16.0f * scale);
    const ImVec2 b1(p1.x - 16.0f * scale, p1.y - 8.0f * scale);
    dl->AddRectFilled(b0, b1, U32(kColBadgeBg), 4.0f * scale);
    dl->AddRectFilled(b0, ImVec2(b0.x + (b1.x - b0.x) * ratio, b1.y), U32(barCol), 4.0f * scale);

    ImGui::SetCursorScreenPos(ImVec2(p0.x, p1.y + 8.0f * scale));
}

static void DrawFloatingTogglePill(SkinAnimMenuState& state) {
    const float scale = state.uiScale;
    const ImVec2 pillSize(112.0f * scale, 42.0f * scale);

    ImGui::SetNextWindowPos(ImVec2(state.toggleBtnX, state.toggleBtnY), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(pillSize, ImGuiCond_Always);

    const ImGuiWindowFlags flags =
        ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
        ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoSavedSettings |
        ImGuiWindowFlags_NoBackground;

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    if (ImGui::Begin("##DamzFloatingPill", nullptr, flags)) {
        const ImVec2 pos = ImGui::GetWindowPos();
        state.toggleBtnX = pos.x;
        state.toggleBtnY = pos.y;

        ImDrawList* dl = ImGui::GetWindowDrawList();
        const ImVec2 p0 = pos;
        const ImVec2 p1(pos.x + pillSize.x, pos.y + pillSize.y);
        const float r = pillSize.y * 0.5f;

        // Shadow + sleek obsidian capsule
        dl->AddRectFilled(ImVec2(p0.x, p0.y + 3.0f), ImVec2(p1.x, p1.y + 3.0f), IM_COL32(0, 0, 0, 120), r);
        dl->AddRectFilled(p0, p1, U32(state.menuOpen ? kColPillBg : kColBg), r);
        dl->AddRect(p0, p1, U32(state.customActive ? kColAccent : kColBorder), r, 0, 1.4f);

        // Live indigo status dot
        const ImVec2 dotC(p0.x + 20.0f * scale, p0.y + r);
        if (state.customActive) {
            dl->AddCircleFilled(dotC, 8.0f * scale, U32(kColAccent, 0.28f));
        }
        dl->AddCircleFilled(dotC, 4.6f * scale, U32(state.customActive ? kColAccentLight : kColTextMuted));

        const char* label = state.menuOpen ? "CLOSE" : "DAMZ";
        const ImVec2 tSz = ImGui::CalcTextSize(label);
        dl->AddText(ImVec2(p0.x + 34.0f * scale, p0.y + (pillSize.y - tSz.y) * 0.5f),
                    U32(kColTextPrimary), label);

        ImGui::SetCursorScreenPos(p0);
        ImGui::InvisibleButton("##pill_hit", pillSize);
        if (ImGui::IsItemActive() && ImGui::IsMouseDragging(0, 4.0f)) {
            const ImVec2 d = ImGui::GetIO().MouseDelta;
            ImGui::SetWindowPos(ImVec2(pos.x + d.x, pos.y + d.y));
        } else if (ImGui::IsItemHovered() && ImGui::IsMouseReleased(0) && !ImGui::IsMouseDragging(0, 6.0f)) {
            state.menuOpen = !state.menuOpen;
        }
    }
    ImGui::End();
    ImGui::PopStyleVar();
}

static void DrawModulesTab(SkinAnimMenuState& state, const SkinAnimMenuCallbacks& callbacks, float scale) {
    // Sub-filter strip matching "Combat | Movement | Visuals | Render"
    if (DrawPillNavButton("All", g_moduleFilter == 0, scale, false)) g_moduleFilter = 0;
    ImGui::SameLine(0, 6.0f * scale);
    if (DrawPillNavButton("Core", g_moduleFilter == 1, scale, false)) g_moduleFilter = 1;
    ImGui::SameLine(0, 6.0f * scale);
    if (DrawPillNavButton("Locomotion", g_moduleFilter == 2, scale, false)) g_moduleFilter = 2;

    ImGui::Dummy(ImVec2(0, 8.0f * scale));

    auto notify = [&]() {
        if (callbacks.onSettingsChanged) callbacks.onSettingsChanged();
    };

    if (g_moduleFilter == 0 || g_moduleFilter == 1) {
        char animDetail[128];
        std::snprintf(animDetail, sizeof(animDetail),
                      "Model: %s (%d), Block: %s, Mapped: %u",
                      state.activeModelName.c_str(),
                      state.activeModelIndex,
                      state.activePrivateBlock.empty() ? "vanilla" : state.activePrivateBlock.c_str(),
                      state.activeMappedAnims);
        if (DrawModuleRow("##mod_master", "Skin Animations", animDetail,
                          state.customActive ? "ACTIVE" : "STANDBY",
                          &state.masterEnabled, scale)) {
            notify();
        }
    }

    if (g_moduleFilter == 0 || g_moduleFilter == 2) {
        if (DrawModuleRow("##mod_walk", "Walk Redirect", "Mode: Locomotion, Target: Player walk cycle",
                          "WALK", &state.redirectWalk, scale)) {
            notify();
        }
        if (DrawModuleRow("##mod_run", "Run Redirect", "Mode: Locomotion, Target: Jog & run animation",
                          "RUN", &state.redirectRun, scale)) {
            notify();
        }
        if (DrawModuleRow("##mod_sprint", "Sprint Redirect", "Mode: Locomotion, Target: Fast sprint loop",
                          "SPRINT", &state.redirectSprint, scale)) {
            notify();
        }
        if (DrawModuleRow("##mod_idle", "Idle Redirect", "Mode: Locomotion, Target: Standing idle pose",
                          "IDLE", &state.redirectIdle, scale)) {
            notify();
        }
    }
}

static void DrawCacheTab(SkinAnimMenuState& state, const SkinAnimMenuCallbacks& callbacks, float scale) {
    auto notify = [&]() {
        if (callbacks.onSettingsChanged) callbacks.onSettingsChanged();
    };

    char cacheDetail[128];
    const std::string sizeStr = FormatBytes(state.cacheTotalBytes);
    std::snprintf(cacheDetail, sizeof(cacheDetail),
                  "Files: %u, Size: %s, Path: .prepared/",
                  state.cacheFileCount, sizeStr.c_str());

    if (DrawModuleRow("##mod_autodel", "Auto-Clean Cache", "Delete temp .ifp payload after memory load",
                      "AUTO", &state.autoDeletePreparedAfterLoad, scale)) {
        notify();
    }
    DrawActionRow("##act_clearcache", "Cache Storage", cacheDetail,
                  "Clear Cache", true, callbacks.onClearCache, scale);
    DrawActionRow("##act_rescan", "IFP Inventory",
                  state.detectedIfpFiles.empty() ? "No custom .ifp detected" : "Rescan skins folder for changes",
                  "Rescan", false, callbacks.onRescanIfps, scale);

    if (!state.detectedIfpFiles.empty()) {
        for (size_t i = 0; i < state.detectedIfpFiles.size(); ++i) {
            char rowId[32];
            std::snprintf(rowId, sizeof(rowId), "##ifp_%zu", i);
            DrawModuleRow(rowId, state.detectedIfpFiles[i].c_str(), "Source: custom skin animation",
                          "IFP", nullptr, scale);
        }
    }
}

static void DrawDebugTab(SkinAnimMenuState& state, const SkinAnimMenuCallbacks& callbacks, float scale) {
    auto notify = [&]() {
        if (callbacks.onSettingsChanged) callbacks.onSettingsChanged();
    };

    if (DrawModuleRow("##mod_verbose", "Verbose Logging", "Log redirect diagnostics & transition states",
                      "LOG", &state.verboseLogging, scale)) {
        notify();
    }

    DrawPoolBarRow("Animation Blocks Pool", state.poolBlocksUsed, state.poolBlocksLimit, scale);
    DrawPoolBarRow("Animation Entries Pool", state.poolAnimsUsed, state.poolAnimsLimit, scale);

    char diagDetail[128];
    std::snprintf(diagDetail, sizeof(diagDetail),
                  "Group: %d, AnimID: %d, Flags: 0x%X, Tpl: %s, Refs: %u",
                  state.lastRedirectGroup, state.lastRedirectAnimId,
                  static_cast<unsigned>(state.lastRedirectFlags),
                  state.lastRedirectTplOk ? "OK" : "-",
                  static_cast<unsigned>(state.probeRefs));
    DrawActionRow("##act_reload", "Last Redirect", diagDetail,
                  "Reload", false, callbacks.onForceReload, scale);
    DrawActionRow("##act_clearlog", "Plugin Log",
                  state.lastStatusMessage.empty() ? "DamzSkinAnimation.log" : state.lastStatusMessage.c_str(),
                  "Clear Log", false, callbacks.onClearLog, scale);
}

} // namespace

void ApplyMaterialFlatTheme(float uiScale) {
    ImGuiStyle& style = ImGui::GetStyle();
    style.WindowRounding   = 14.0f * uiScale;
    style.ChildRounding    = 10.0f * uiScale;
    style.FrameRounding    = 8.0f * uiScale;
    style.PopupRounding    = 10.0f * uiScale;
    style.ScrollbarRounding = 6.0f * uiScale;
    style.GrabRounding     = 6.0f * uiScale;
    style.WindowBorderSize = 1.0f;
    style.FrameBorderSize  = 0.0f;
    style.WindowPadding    = ImVec2(16.0f * uiScale, 14.0f * uiScale);
    style.ItemSpacing      = ImVec2(8.0f * uiScale, 6.0f * uiScale);

    ImVec4* c = style.Colors;
    c[ImGuiCol_WindowBg]         = kColBg;
    c[ImGuiCol_Border]           = kColBorder;
    c[ImGuiCol_Text]             = kColTextPrimary;
    c[ImGuiCol_TextDisabled]     = kColTextMuted;
    c[ImGuiCol_ChildBg]          = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_ScrollbarBg]      = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_ScrollbarGrab]    = kColBorder;
    c[ImGuiCol_ScrollbarGrabHovered] = kColAccent;
    c[ImGuiCol_Button]           = kColPillBg;
    c[ImGuiCol_ButtonHovered]    = kColRowHover;
    c[ImGuiCol_ButtonActive]     = kColAccent;
    c[ImGuiCol_Separator]        = kColBorder;
}

void DrawSkinAnimMenu(SkinAnimMenuState& state, const SkinAnimMenuCallbacks& callbacks) {
    const float scale = state.uiScale;
    DrawFloatingTogglePill(state);

    if (!state.menuOpen) {
        return;
    }

    const ImVec2 display = ImGui::GetIO().DisplaySize;
    const float winW = std::min(display.x * 0.88f, 680.0f * scale);
    const float winH = std::min(display.y * 0.84f, 460.0f * scale);

    ImGui::SetNextWindowPos(ImVec2((display.x - winW) * 0.5f, (display.y - winH) * 0.5f), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(winW, winH), ImGuiCond_Always);

    const ImGuiWindowFlags flags =
        ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
        ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoMove |
        ImGuiWindowFlags_NoSavedSettings;

    if (ImGui::Begin("##DamzSkinAnimMain", &state.menuOpen, flags)) {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const ImVec2 wPos = ImGui::GetWindowPos();

        // Top Brand Header ("DAMZ" bold wordmark like reference + utility icons on right)
        const float headerH = 38.0f * scale;
        dl->AddText(ImGui::GetFont(), ImGui::GetFontSize() * 1.30f,
                    ImVec2(wPos.x + 18.0f * scale, wPos.y + 12.0f * scale),
                    U32(kColTextPrimary), "DAMZ");
        const float logoW = ImGui::CalcTextSize("DAMZ").x * 1.30f;
        dl->AddText(ImVec2(wPos.x + 18.0f * scale + logoW + 8.0f * scale, wPos.y + 16.0f * scale),
                    U32(kColAccentLight), "ANIM");

        // Top-right action buttons (Save + Close X)
        const float btnH = 28.0f * scale;
        ImGui::SetCursorScreenPos(ImVec2(wPos.x + winW - 118.0f * scale, wPos.y + 12.0f * scale));
        ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 8.0f * scale);
        ImGui::PushStyleColor(ImGuiCol_Button, kColPillBg);
        if (ImGui::Button("Save", ImVec2(62.0f * scale, btnH)) && callbacks.onSaveConfig) {
            callbacks.onSaveConfig();
        }
        ImGui::SameLine(0, 8.0f * scale);
        ImGui::PushStyleColor(ImGuiCol_Button, kColRow);
        if (ImGui::Button("X", ImVec2(32.0f * scale, btnH))) {
            state.menuOpen = false;
        }
        ImGui::PopStyleColor(2);
        ImGui::PopStyleVar();

        // Primary Nav Row ("Modules | Cache | Debug")
        ImGui::SetCursorScreenPos(ImVec2(wPos.x + 16.0f * scale, wPos.y + 14.0f * scale + headerH));
        if (DrawPillNavButton("Modules", g_activeTab == 0, scale, true)) g_activeTab = 0;
        ImGui::SameLine(0, 6.0f * scale);
        if (DrawPillNavButton("Cache", g_activeTab == 1, scale, true)) g_activeTab = 1;
        ImGui::SameLine(0, 6.0f * scale);
        if (DrawPillNavButton("Debug", g_activeTab == 2, scale, true)) g_activeTab = 2;

        // Subtle live status tag on far right of nav row
        char statusChip[40];
        std::snprintf(statusChip, sizeof(statusChip), "ID %d", state.activeModelIndex);
        const ImVec2 scSz = ImGui::CalcTextSize(statusChip);
        const ImVec2 chipP1(wPos.x + winW - 16.0f * scale, wPos.y + 14.0f * scale + headerH + 29.0f * scale);
        const ImVec2 chipP0(chipP1.x - scSz.x - 20.0f * scale, chipP1.y - 24.0f * scale);
        dl->AddRectFilled(chipP0, chipP1, U32(kColBadgeBg), 7.0f * scale);
        dl->AddRect(chipP0, chipP1, U32(state.customActive ? kColAccent : kColBorder), 7.0f * scale, 0, 1.0f);
        dl->AddText(ImVec2(chipP0.x + 10.0f * scale, chipP0.y + (24.0f * scale - scSz.y) * 0.5f),
                    U32(state.customActive ? kColAccentLight : kColTextMuted), statusChip);

        // Thin hairline divider
        const float divY = wPos.y + headerH + 54.0f * scale;
        dl->AddLine(ImVec2(wPos.x + 16.0f * scale, divY), ImVec2(wPos.x + winW - 16.0f * scale, divY), U32(kColBorder), 1.0f);

        // Scrollable content area
        ImGui::SetCursorScreenPos(ImVec2(wPos.x + 16.0f * scale, divY + 10.0f * scale));
        ImGui::BeginChild("##DamzScrollBody", ImVec2(winW - 32.0f * scale, winH - (divY - wPos.y) - 22.0f * scale), false);
        if (g_activeTab == 0) {
            DrawModulesTab(state, callbacks, scale);
        } else if (g_activeTab == 1) {
            DrawCacheTab(state, callbacks, scale);
        } else {
            DrawDebugTab(state, callbacks, scale);
        }
        ImGui::EndChild();
    }
    ImGui::End();
}

} // namespace damz::ui
