#include "SkinAnimMenu.h"

#include "imgui.h"
#include <algorithm>
#include <cstdio>
#include <string>

namespace damz::ui {
namespace {

static int g_activeTab = 0;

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

static void DrawPoolMeter(const char* label, int used, int limit) {
    const float safeLimit = static_cast<float>(std::max(1, limit));
    const float ratio = std::clamp(static_cast<float>(std::max(0, used)) / safeLimit, 0.0f, 1.0f);
    char overlay[96];
    std::snprintf(overlay, sizeof(overlay), "%d / %d", used, limit);
    ImGui::TextUnformatted(label);
    ImGui::ProgressBar(ratio, ImVec2(-1.0f, 14.0f), overlay);
}

static void DrawModules(SkinAnimMenuState& state, const SkinAnimMenuCallbacks& callbacks) {
    ImGui::TextDisabled("CUSTOM SKIN ANIMATION");
    ImGui::Separator();

    bool changed = false;
    changed |= ImGui::Checkbox("Enable skin animation", &state.masterEnabled);
    ImGui::SameLine();
    ImGui::TextDisabled(state.customActive ? "[ACTIVE]" : "[WAITING FOR SKIN]");

    ImGui::Spacing();
    ImGui::TextUnformatted("Animation channels");
    ImGui::Indent(8.0f);
    changed |= ImGui::Checkbox("Walk", &state.redirectWalk);
    changed |= ImGui::Checkbox("Run", &state.redirectRun);
    changed |= ImGui::Checkbox("Sprint", &state.redirectSprint);
    changed |= ImGui::Checkbox("Idle", &state.redirectIdle);
    ImGui::Unindent(8.0f);

    if (changed) NotifySettingsChanged(callbacks);

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::TextUnformatted("Detected player");
    ImGui::Text("Model: %s", state.activeModelName.empty() ? "none" : state.activeModelName.c_str());
    ImGui::Text("Model ID: %d", state.activeModelIndex);
    ImGui::Text("Animation block: %s",
                state.activePrivateBlock.empty() ? "vanilla" : state.activePrivateBlock.c_str());
    ImGui::Text("Mapped animations: %u", state.activeMappedAnims);
    if (!state.lastStatusMessage.empty()) {
        ImGui::TextWrapped("Status: %s", state.lastStatusMessage.c_str());
    }
}

static void DrawCache(SkinAnimMenuState& state, const SkinAnimMenuCallbacks& callbacks) {
    bool changed = ImGui::Checkbox("Delete Prepared files after successful load",
                                   &state.autoDeletePreparedAfterLoad);
    if (changed) NotifySettingsChanged(callbacks);

    ImGui::Separator();
    ImGui::TextUnformatted("Prepared cache");
    ImGui::Text("Files: %u", state.cacheFileCount);
    const std::string total = FormatBytes(state.cacheTotalBytes);
    ImGui::Text("Total size: %s", total.c_str());

    if (ImGui::Button("Rescan IFP folder", ImVec2(-1.0f, 42.0f))) {
        if (callbacks.onRescanIfps) callbacks.onRescanIfps();
    }
    if (ImGui::Button("Clear Prepared cache", ImVec2(-1.0f, 42.0f))) {
        if (callbacks.onClearCache) callbacks.onClearCache();
    }

    ImGui::Spacing();
    ImGui::Text("Animation files (%zu)", state.detectedIfpFiles.size());
    ImGui::BeginChild("##SkinAnimFileList", ImVec2(0.0f, 0.0f), true);
    if (state.detectedIfpFiles.empty()) {
        ImGui::TextDisabled("No IFP files found in the Animations folder.");
    } else {
        for (const std::string& file : state.detectedIfpFiles) {
            ImGui::BulletText("%s", file.c_str());
        }
    }
    ImGui::EndChild();
}

static void DrawDiagnostics(SkinAnimMenuState& state, const SkinAnimMenuCallbacks& callbacks) {
    bool changed = ImGui::Checkbox("Verbose logging", &state.verboseLogging);
    if (changed) NotifySettingsChanged(callbacks);

    ImGui::Separator();
    ImGui::TextUnformatted("Animation memory pools");
    DrawPoolMeter("Animation blocks", state.poolBlocksUsed, state.poolBlocksLimit);
    DrawPoolMeter("Animation entries", state.poolAnimsUsed, state.poolAnimsLimit);

    ImGui::Separator();
    ImGui::TextUnformatted("Last animation redirect");
    ImGui::Text("Group: %d    Animation ID: %d",
                state.lastRedirectGroup, state.lastRedirectAnimId);
    ImGui::Text("Flags: 0x%X    Template: %s",
                static_cast<unsigned>(state.lastRedirectFlags),
                state.lastRedirectTplOk ? "OK" : "not available");
    ImGui::Text("Loaded refs: %u", static_cast<unsigned>(state.probeRefs));

    if (ImGui::Button("Reload animation data", ImVec2(-1.0f, 42.0f))) {
        if (callbacks.onForceReload) callbacks.onForceReload();
    }
    if (ImGui::Button("Clear plugin log", ImVec2(-1.0f, 42.0f))) {
        if (callbacks.onClearLog) callbacks.onClearLog();
    }
    if (!state.lastStatusMessage.empty()) {
        ImGui::TextWrapped("Last status: %s", state.lastStatusMessage.c_str());
    }
}

static void DrawFloatingButton(SkinAnimMenuState& state, float scale) {
    const ImVec2 display = ImGui::GetIO().DisplaySize;
    const float width = 104.0f * scale;
    const float height = 44.0f * scale;

    state.toggleBtnX = std::clamp(state.toggleBtnX, 4.0f, std::max(4.0f, display.x - width - 4.0f));
    state.toggleBtnY = std::clamp(state.toggleBtnY, 4.0f, std::max(4.0f, display.y - height - 4.0f));

    ImGui::SetNextWindowPos(ImVec2(state.toggleBtnX, state.toggleBtnY), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(width, height), ImGuiCond_Always);
    const ImGuiWindowFlags flags =
        ImGuiWindowFlags_NoDecoration |
        ImGuiWindowFlags_NoBackground |
        ImGuiWindowFlags_NoSavedSettings |
        ImGuiWindowFlags_NoNavFocus |
        ImGuiWindowFlags_NoFocusOnAppearing;

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    if (ImGui::Begin("##DamzSkinAnimationButton", nullptr, flags)) {
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.10f, 0.12f, 0.19f, 0.96f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.20f, 0.23f, 0.36f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.28f, 0.31f, 0.55f, 1.0f));
        ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, height * 0.42f);
        const bool clicked = ImGui::Button(state.menuOpen ? "CLOSE" : "DAMZ",
                                           ImVec2(width, height));
        const bool dragging = ImGui::IsItemActive() && ImGui::IsMouseDragging(0, 5.0f);
        if (dragging) {
            const ImVec2 delta = ImGui::GetIO().MouseDelta;
            state.toggleBtnX += delta.x;
            state.toggleBtnY += delta.y;
        } else if (clicked) {
            state.menuOpen = !state.menuOpen;
        }
        ImGui::PopStyleVar();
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
    style.WindowRounding = 12.0f;
    style.ChildRounding = 8.0f;
    style.FrameRounding = 7.0f;
    style.PopupRounding = 8.0f;
    style.ScrollbarRounding = 6.0f;
    style.GrabRounding = 6.0f;
    style.WindowBorderSize = 1.0f;
    style.FrameBorderSize = 0.0f;
    style.WindowPadding = ImVec2(14.0f, 12.0f);
    style.FramePadding = ImVec2(10.0f, 8.0f);
    style.ItemSpacing = ImVec2(9.0f, 8.0f);
    style.ItemInnerSpacing = ImVec2(8.0f, 6.0f);

    ImVec4* colors = style.Colors;
    colors[ImGuiCol_Text] = ImVec4(0.94f, 0.95f, 0.98f, 1.0f);
    colors[ImGuiCol_TextDisabled] = ImVec4(0.53f, 0.57f, 0.65f, 1.0f);
    colors[ImGuiCol_WindowBg] = ImVec4(0.055f, 0.063f, 0.086f, 0.97f);
    colors[ImGuiCol_ChildBg] = ImVec4(0.075f, 0.083f, 0.11f, 1.0f);
    colors[ImGuiCol_Border] = ImVec4(0.18f, 0.20f, 0.26f, 1.0f);
    colors[ImGuiCol_FrameBg] = ImVec4(0.12f, 0.14f, 0.19f, 1.0f);
    colors[ImGuiCol_FrameBgHovered] = ImVec4(0.17f, 0.20f, 0.29f, 1.0f);
    colors[ImGuiCol_FrameBgActive] = ImVec4(0.20f, 0.23f, 0.35f, 1.0f);
    colors[ImGuiCol_CheckMark] = ImVec4(0.48f, 0.52f, 1.0f, 1.0f);
    colors[ImGuiCol_SliderGrab] = ImVec4(0.43f, 0.47f, 0.95f, 1.0f);
    colors[ImGuiCol_SliderGrabActive] = ImVec4(0.56f, 0.59f, 1.0f, 1.0f);
    colors[ImGuiCol_Button] = ImVec4(0.14f, 0.16f, 0.23f, 1.0f);
    colors[ImGuiCol_ButtonHovered] = ImVec4(0.20f, 0.23f, 0.34f, 1.0f);
    colors[ImGuiCol_ButtonActive] = ImVec4(0.28f, 0.31f, 0.52f, 1.0f);
    colors[ImGuiCol_Header] = ImVec4(0.17f, 0.19f, 0.28f, 1.0f);
    colors[ImGuiCol_HeaderHovered] = ImVec4(0.21f, 0.24f, 0.36f, 1.0f);
    colors[ImGuiCol_HeaderActive] = ImVec4(0.25f, 0.28f, 0.45f, 1.0f);
    colors[ImGuiCol_Tab] = ImVec4(0.10f, 0.12f, 0.18f, 1.0f);
    colors[ImGuiCol_TabHovered] = ImVec4(0.22f, 0.25f, 0.39f, 1.0f);
    colors[ImGuiCol_TabSelected] = ImVec4(0.19f, 0.22f, 0.35f, 1.0f);
    colors[ImGuiCol_Separator] = ImVec4(0.18f, 0.20f, 0.26f, 1.0f);
}

void DrawSkinAnimMenu(SkinAnimMenuState& state, const SkinAnimMenuCallbacks& callbacks) {
    const float scale = std::clamp(state.uiScale, 0.85f, 1.20f);
    const ImVec2 display = ImGui::GetIO().DisplaySize;

    if (state.menuOpen) {
        const float width = std::max(280.0f, std::min(display.x * 0.90f, 620.0f * scale));
        const float height = std::max(240.0f, std::min(display.y * 0.84f, 620.0f * scale));
        ImGui::SetNextWindowPos(ImVec2((display.x - width) * 0.5f,
                                      (display.y - height) * 0.5f), ImGuiCond_Always);
        ImGui::SetNextWindowSize(ImVec2(width, height), ImGuiCond_Always);

        const ImGuiWindowFlags flags =
            ImGuiWindowFlags_NoCollapse |
            ImGuiWindowFlags_NoSavedSettings |
            ImGuiWindowFlags_NoResize;

        if (ImGui::Begin("DAMZ  |  SKIN ANIMATION", &state.menuOpen, flags)) {
            ImGui::TextDisabled("GTA SAN ANDREAS ANDROID 2.10  •  ARM64");
            ImGui::SameLine();
            if (ImGui::SmallButton("SAVE")) {
                if (callbacks.onSaveConfig) callbacks.onSaveConfig();
            }
            ImGui::Separator();

            char modelLine[160];
            std::snprintf(modelLine, sizeof(modelLine), "Skin: %s  |  ID: %d  |  Mapped: %u",
                          state.activeModelName.empty() ? "none" : state.activeModelName.c_str(),
                          state.activeModelIndex, state.activeMappedAnims);
            ImGui::TextWrapped("%s", modelLine);

            if (ImGui::BeginTabBar("##DamzSkinAnimTabs")) {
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
    }

    // Draw last so the touch control remains above the menu and other widgets.
    DrawFloatingButton(state, scale);
}

} // namespace damz::ui
