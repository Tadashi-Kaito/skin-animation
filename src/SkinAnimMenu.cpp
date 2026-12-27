#include "SkinAnimMenu.h"

#include "imgui.h"
#include <algorithm>
#include <cstdio>
#include <string>

namespace damz::ui {
namespace {

static std::string FormatBytes(uint64_t bytes) {
    char out[48];
    if (bytes < 1024ULL) {
        std::snprintf(out, sizeof(out), "%llu B", static_cast<unsigned long long>(bytes));
    } else if (bytes < 1024ULL * 1024ULL) {
        std::snprintf(out, sizeof(out), "%.1f KB", static_cast<double>(bytes) / 1024.0);
    } else {
        std::snprintf(out, sizeof(out), "%.2f MB",
                      static_cast<double>(bytes) / (1024.0 * 1024.0));
    }
    return out;
}

static void NotifySettingsChanged(const SkinAnimMenuCallbacks& callbacks) {
    if (callbacks.onSettingsChanged) callbacks.onSettingsChanged();
}

static void SectionLabel(const char* label, const char* detail = nullptr) {
    ImGui::TextUnformatted(label);
    if (detail && detail[0]) {
        ImGui::SameLine();
        ImGui::TextDisabled("%s", detail);
    }
}

static void DrawPoolMeter(const char* label, int used, int limit) {
    const float safeLimit = static_cast<float>(std::max(1, limit));
    const float ratio = std::clamp(static_cast<float>(std::max(0, used)) / safeLimit, 0.0f, 1.0f);
    char overlay[96];
    std::snprintf(overlay, sizeof(overlay), "%d / %d", used, limit);
    ImGui::TextUnformatted(label);
    ImGui::ProgressBar(ratio, ImVec2(-1.0f, 13.0f), overlay);
}

static void DrawModules(SkinAnimMenuState& state, const SkinAnimMenuCallbacks& callbacks) {
    if (ImGui::BeginChild("##SkinAnimActivationCard", ImVec2(0.0f, 78.0f), true)) {
        SectionLabel("ANIMATION SYSTEM", state.customActive ? "ACTIVE" : "STANDBY");
        bool changed = ImGui::Checkbox("Enable skin animation", &state.masterEnabled);
        ImGui::SameLine();
        ImGui::TextDisabled(state.customActive ? "[ACTIVE]" : "[WAITING FOR SKIN]");
        if (changed) NotifySettingsChanged(callbacks);
    }
    ImGui::EndChild();

    ImGui::Spacing();
    if (ImGui::BeginChild("##SkinAnimChannelsCard", ImVec2(0.0f, 144.0f), true)) {
        SectionLabel("Animation channels", "LOCOMOTION");
        ImGui::Separator();
        bool changed = false;
        changed |= ImGui::Checkbox("Walk", &state.redirectWalk);
        ImGui::SameLine(ImGui::GetContentRegionAvail().x * 0.50f);
        changed |= ImGui::Checkbox("Run", &state.redirectRun);
        changed |= ImGui::Checkbox("Sprint", &state.redirectSprint);
        ImGui::SameLine(ImGui::GetContentRegionAvail().x * 0.50f);
        changed |= ImGui::Checkbox("Idle", &state.redirectIdle);
        if (changed) NotifySettingsChanged(callbacks);
    }
    ImGui::EndChild();

    ImGui::Spacing();
    if (ImGui::BeginChild("##SkinAnimPlayerCard", ImVec2(0.0f, 0.0f), true)) {
        SectionLabel("Detected player");
        ImGui::Separator();
        ImGui::Text("Model: %s", state.activeModelName.empty() ? "none" : state.activeModelName.c_str());
        ImGui::Text("Model ID: %d", state.activeModelIndex);
        ImGui::Text("Animation block: %s",
                    state.activePrivateBlock.empty() ? "vanilla" : state.activePrivateBlock.c_str());
        ImGui::Text("Mapped animations: %u", state.activeMappedAnims);
        if (!state.lastStatusMessage.empty()) {
            ImGui::Spacing();
            ImGui::TextWrapped("Status: %s", state.lastStatusMessage.c_str());
        }
    }
    ImGui::EndChild();
}

static void DrawCache(SkinAnimMenuState& state, const SkinAnimMenuCallbacks& callbacks) {
    if (ImGui::BeginChild("##SkinAnimCacheSettings", ImVec2(0.0f, 74.0f), true)) {
        bool changed = ImGui::Checkbox("Delete Prepared files after successful load",
                                       &state.autoDeletePreparedAfterLoad);
        if (changed) NotifySettingsChanged(callbacks);
    }
    ImGui::EndChild();

    ImGui::Spacing();
    if (ImGui::BeginChild("##SkinAnimCacheSummary", ImVec2(0.0f, 82.0f), true)) {
        SectionLabel("Prepared cache");
        const std::string total = FormatBytes(state.cacheTotalBytes);
        ImGui::Text("Files: %u", state.cacheFileCount);
        ImGui::SameLine(ImGui::GetContentRegionAvail().x * 0.50f);
        ImGui::Text("Total size: %s", total.c_str());
    }
    ImGui::EndChild();

    ImGui::Spacing();
    if (ImGui::Button("Rescan IFP folder", ImVec2(-1.0f, 40.0f))) {
        if (callbacks.onRescanIfps) callbacks.onRescanIfps();
    }
    if (ImGui::Button("Clear Prepared cache", ImVec2(-1.0f, 40.0f))) {
        if (callbacks.onClearCache) callbacks.onClearCache();
    }

    ImGui::Spacing();
    SectionLabel("Animation files", nullptr);
    ImGui::SameLine();
    ImGui::TextDisabled("(%zu)", state.detectedIfpFiles.size());
    if (ImGui::BeginChild("##SkinAnimFileList", ImVec2(0.0f, 0.0f), true)) {
        if (state.detectedIfpFiles.empty()) {
            ImGui::TextDisabled("No IFP files found in the Animations folder.");
        } else {
            for (const std::string& file : state.detectedIfpFiles) {
                ImGui::BulletText("%s", file.c_str());
            }
        }
    }
    ImGui::EndChild();
}

static void DrawDiagnostics(SkinAnimMenuState& state, const SkinAnimMenuCallbacks& callbacks) {
    if (ImGui::BeginChild("##SkinAnimLoggingCard", ImVec2(0.0f, 62.0f), true)) {
        bool changed = ImGui::Checkbox("Verbose logging", &state.verboseLogging);
        if (changed) NotifySettingsChanged(callbacks);
    }
    ImGui::EndChild();

    ImGui::Spacing();
    if (ImGui::BeginChild("##SkinAnimPoolCard", ImVec2(0.0f, 126.0f), true)) {
        SectionLabel("Animation memory pools");
        ImGui::Separator();
        DrawPoolMeter("Animation blocks", state.poolBlocksUsed, state.poolBlocksLimit);
        DrawPoolMeter("Animation entries", state.poolAnimsUsed, state.poolAnimsLimit);
    }
    ImGui::EndChild();

    ImGui::Spacing();
    if (ImGui::BeginChild("##SkinAnimRedirectCard", ImVec2(0.0f, 110.0f), true)) {
        SectionLabel("Last animation redirect");
        ImGui::Separator();
        ImGui::Text("Group: %d    Animation ID: %d",
                    state.lastRedirectGroup, state.lastRedirectAnimId);
        ImGui::Text("Flags: 0x%X    Template: %s",
                    static_cast<unsigned>(state.lastRedirectFlags),
                    state.lastRedirectTplOk ? "OK" : "not available");
        ImGui::Text("Loaded refs: %u", static_cast<unsigned>(state.probeRefs));
    }
    ImGui::EndChild();

    ImGui::Spacing();
    if (ImGui::Button("Reload animation data", ImVec2(-1.0f, 40.0f))) {
        if (callbacks.onForceReload) callbacks.onForceReload();
    }
    if (ImGui::Button("Clear plugin log", ImVec2(-1.0f, 40.0f))) {
        if (callbacks.onClearLog) callbacks.onClearLog();
    }
    if (!state.lastStatusMessage.empty()) {
        ImGui::Spacing();
        ImGui::TextWrapped("Last status: %s", state.lastStatusMessage.c_str());
    }
}

static void DrawFloatingButton(SkinAnimMenuState& state, float scale) {
    const ImVec2 display = ImGui::GetIO().DisplaySize;
    const float size = 46.0f * scale;

    state.toggleBtnX = std::clamp(state.toggleBtnX, 4.0f, std::max(4.0f, display.x - size - 4.0f));
    state.toggleBtnY = std::clamp(state.toggleBtnY, 4.0f, std::max(4.0f, display.y - size - 4.0f));

    ImGui::SetNextWindowPos(ImVec2(state.toggleBtnX, state.toggleBtnY), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(size, size), ImGuiCond_Always);
    const ImGuiWindowFlags flags =
        ImGuiWindowFlags_NoDecoration |
        ImGuiWindowFlags_NoBackground |
        ImGuiWindowFlags_NoSavedSettings |
        ImGuiWindowFlags_NoNavFocus |
        ImGuiWindowFlags_NoFocusOnAppearing;

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    if (ImGui::Begin("##DamzSkinAnimationButton", nullptr, flags)) {
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.075f, 0.085f, 0.12f, 0.82f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.16f, 0.19f, 0.28f, 0.94f));
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.25f, 0.29f, 0.46f, 0.98f));
        ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, size * 0.5f);
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(0.0f, 0.0f));

        const char* iconLabel = state.menuOpen ? "X" : "D";
        const ImVec2 labelSize = ImGui::CalcTextSize(iconLabel);
        ImGui::SetCursorPos(ImVec2((size - labelSize.x) * 0.5f, (size - labelSize.y) * 0.5f));
        const bool clicked = ImGui::Button(iconLabel, ImVec2(size, size));
        const bool dragging = ImGui::IsItemActive() && ImGui::IsMouseDragging(0, 5.0f);
        if (dragging) {
            const ImVec2 delta = ImGui::GetIO().MouseDelta;
            state.toggleBtnX += delta.x;
            state.toggleBtnY += delta.y;
        } else if (clicked) {
            state.menuOpen = !state.menuOpen;
        }

        ImGui::PopStyleVar(2);
        ImGui::PopStyleColor(3);
    }
    ImGui::End();
    ImGui::PopStyleVar();
}

} // namespace

void ApplyMaterialFlatTheme(float uiScale) {
    const float scale = std::clamp(uiScale, 0.85f, 1.20f);
    ImGuiStyle& style = ImGui::GetStyle();
    style.ScaleAllSizes(scale);
    style.Alpha = 1.0f;
    style.WindowRounding = 15.0f;
    style.ChildRounding = 11.0f;
    style.FrameRounding = 8.0f;
    style.PopupRounding = 10.0f;
    style.ScrollbarRounding = 7.0f;
    style.GrabRounding = 7.0f;
    style.TabRounding = 8.0f;
    style.WindowBorderSize = 1.0f;
    style.ChildBorderSize = 1.0f;
    style.FrameBorderSize = 0.0f;
    style.WindowPadding = ImVec2(16.0f, 15.0f);
    style.FramePadding = ImVec2(11.0f, 8.0f);
    style.ItemSpacing = ImVec2(10.0f, 9.0f);
    style.ItemInnerSpacing = ImVec2(8.0f, 6.0f);
    style.IndentSpacing = 17.0f;
    style.ScrollbarSize = 8.0f;

    ImVec4* colors = style.Colors;
    colors[ImGuiCol_Text] = ImVec4(0.93f, 0.95f, 0.99f, 1.0f);
    colors[ImGuiCol_TextDisabled] = ImVec4(0.52f, 0.57f, 0.67f, 1.0f);
    colors[ImGuiCol_WindowBg] = ImVec4(0.035f, 0.045f, 0.068f, 0.88f);
    colors[ImGuiCol_ChildBg] = ImVec4(0.075f, 0.090f, 0.125f, 0.58f);
    colors[ImGuiCol_PopupBg] = ImVec4(0.055f, 0.065f, 0.095f, 0.96f);
    colors[ImGuiCol_Border] = ImVec4(0.34f, 0.39f, 0.52f, 0.22f);
    colors[ImGuiCol_BorderShadow] = ImVec4(0.0f, 0.0f, 0.0f, 0.0f);
    colors[ImGuiCol_FrameBg] = ImVec4(0.13f, 0.15f, 0.21f, 0.72f);
    colors[ImGuiCol_FrameBgHovered] = ImVec4(0.19f, 0.23f, 0.33f, 0.86f);
    colors[ImGuiCol_FrameBgActive] = ImVec4(0.23f, 0.28f, 0.42f, 0.94f);
    colors[ImGuiCol_CheckMark] = ImVec4(0.57f, 0.64f, 1.0f, 1.0f);
    colors[ImGuiCol_SliderGrab] = ImVec4(0.43f, 0.52f, 0.92f, 0.88f);
    colors[ImGuiCol_SliderGrabActive] = ImVec4(0.62f, 0.69f, 1.0f, 1.0f);
    colors[ImGuiCol_Button] = ImVec4(0.15f, 0.18f, 0.26f, 0.76f);
    colors[ImGuiCol_ButtonHovered] = ImVec4(0.22f, 0.27f, 0.40f, 0.92f);
    colors[ImGuiCol_ButtonActive] = ImVec4(0.29f, 0.35f, 0.54f, 0.98f);
    colors[ImGuiCol_Header] = ImVec4(0.15f, 0.19f, 0.29f, 0.72f);
    colors[ImGuiCol_HeaderHovered] = ImVec4(0.21f, 0.26f, 0.40f, 0.88f);
    colors[ImGuiCol_HeaderActive] = ImVec4(0.27f, 0.33f, 0.51f, 0.96f);
    colors[ImGuiCol_Tab] = ImVec4(0.085f, 0.105f, 0.15f, 0.60f);
    colors[ImGuiCol_TabHovered] = ImVec4(0.20f, 0.25f, 0.39f, 0.88f);
    colors[ImGuiCol_TabSelected] = ImVec4(0.19f, 0.24f, 0.39f, 0.94f);
    colors[ImGuiCol_TabDimmed] = ImVec4(0.065f, 0.080f, 0.115f, 0.65f);
    colors[ImGuiCol_TabDimmedSelected] = ImVec4(0.14f, 0.18f, 0.29f, 0.90f);
    colors[ImGuiCol_Separator] = ImVec4(0.34f, 0.39f, 0.52f, 0.24f);
    colors[ImGuiCol_SeparatorHovered] = ImVec4(0.48f, 0.57f, 0.83f, 0.70f);
    colors[ImGuiCol_SeparatorActive] = ImVec4(0.56f, 0.65f, 0.98f, 0.94f);
    colors[ImGuiCol_ResizeGrip] = ImVec4(0.36f, 0.44f, 0.72f, 0.25f);
    colors[ImGuiCol_ResizeGripHovered] = ImVec4(0.47f, 0.56f, 0.88f, 0.65f);
    colors[ImGuiCol_ResizeGripActive] = ImVec4(0.57f, 0.66f, 1.0f, 0.90f);
    colors[ImGuiCol_ScrollbarBg] = ImVec4(0.02f, 0.03f, 0.05f, 0.18f);
    colors[ImGuiCol_ScrollbarGrab] = ImVec4(0.28f, 0.33f, 0.46f, 0.52f);
    colors[ImGuiCol_ScrollbarGrabHovered] = ImVec4(0.40f, 0.47f, 0.65f, 0.76f);
    colors[ImGuiCol_ScrollbarGrabActive] = ImVec4(0.49f, 0.58f, 0.82f, 0.94f);
    colors[ImGuiCol_PlotHistogram] = ImVec4(0.48f, 0.57f, 0.95f, 0.90f);
    colors[ImGuiCol_PlotHistogramHovered] = ImVec4(0.62f, 0.70f, 1.0f, 1.0f);
}

void DrawSkinAnimMenu(SkinAnimMenuState& state, const SkinAnimMenuCallbacks& callbacks) {
    const float scale = std::clamp(state.uiScale, 0.85f, 1.20f);
    const ImVec2 display = ImGui::GetIO().DisplaySize;

    if (state.menuOpen) {
        const float width = std::max(280.0f, std::min(display.x * 0.91f, 620.0f * scale));
        const float height = std::max(240.0f, std::min(display.y * 0.86f, 640.0f * scale));
        ImGui::SetNextWindowPos(ImVec2((display.x - width) * 0.5f,
                                      (display.y - height) * 0.5f), ImGuiCond_Always);
        ImGui::SetNextWindowSize(ImVec2(width, height), ImGuiCond_Always);

        const ImGuiWindowFlags flags =
            ImGuiWindowFlags_NoCollapse |
            ImGuiWindowFlags_NoSavedSettings |
            ImGuiWindowFlags_NoResize;

        ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 15.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(17.0f, 15.0f));
        if (ImGui::Begin("DAMZ  |  SKIN ANIMATION", &state.menuOpen, flags)) {
            ImGui::TextDisabled("GTA SAN ANDREAS ANDROID 2.10  •  ARM64");
            ImGui::SameLine();
            const float saveWidth = 54.0f;
            ImGui::SetCursorPosX(std::max(ImGui::GetCursorPosX(),
                                          ImGui::GetWindowWidth() - saveWidth - 32.0f));
            if (ImGui::SmallButton("SAVE")) {
                if (callbacks.onSaveConfig) callbacks.onSaveConfig();
            }

            ImGui::Spacing();
            ImGui::Separator();
            ImGui::Spacing();

            if (ImGui::BeginChild("##SkinAnimPlayerSummary", ImVec2(0.0f, 64.0f), true)) {
                ImGui::TextDisabled("CURRENT PLAYER");
                ImGui::Text("%s", state.activeModelName.empty() ? "none" : state.activeModelName.c_str());
                ImGui::SameLine();
                ImGui::TextDisabled("ID %d  |  MAPPED %u",
                                    state.activeModelIndex, state.activeMappedAnims);
            }
            ImGui::EndChild();

            ImGui::Spacing();
            if (ImGui::BeginTabBar("##DamzSkinAnimTabs", ImGuiTabBarFlags_FittingPolicyScroll)) {
                if (ImGui::BeginTabItem("Modules")) {
                    DrawModules(state, callbacks);
                    ImGui::EndTabItem();
                }
                if (ImGui::BeginTabItem("Cache")) {
                    DrawCache(state, callbacks);
                    ImGui::EndTabItem();
                }
                if (ImGui::BeginTabItem("Diagnostics")) {
                    DrawDiagnostics(state, callbacks);
                    ImGui::EndTabItem();
                }
                ImGui::EndTabBar();
            }
        }
        ImGui::End();
        ImGui::PopStyleVar(2);
    }

    // Keep the floating control above the menu; its input and action are unchanged.
    DrawFloatingButton(state, scale);
}

} // namespace damz::ui
