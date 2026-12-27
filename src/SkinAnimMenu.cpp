#include "SkinAnimMenu.h"

#include "imgui.h"
#include <algorithm>
#include <cstdio>\n#include <cmath>
#include <string>

namespace damz::ui {
namespace {

static int g_language = 0; // 0 = English, 1 = Bahasa Indonesia
static const char* T(const char* english, const char* indonesian) {
    return g_language == 1 ? indonesian : english;
}

static bool DrawSettingsButton() {
    const float s = ImGui::GetFrameHeight();
    const bool clicked = ImGui::Button("##DamzSettings", ImVec2(s, s));
    const ImVec2 p = ImGui::GetItemRectMin();
    const ImVec2 center(p.x + s * 0.5f, p.y + s * 0.5f);
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const ImU32 col = ImGui::GetColorU32(ImGuiCol_Text);
    draw->AddCircle(center, s * 0.22f, col, 8, 1.8f);
    draw->AddCircleFilled(center, s * 0.075f, col, 8);
    for (int i = 0; i < 8; ++i) {
        const float a = 0.785398163f * i;
        const ImVec2 a0(center.x + std::cos(a) * s * 0.25f, center.y + std::sin(a) * s * 0.25f);
        const ImVec2 a1(center.x + std::cos(a) * s * 0.34f, center.y + std::sin(a) * s * 0.34f);
        draw->AddLine(a0, a1, col, 2.0f);
    }
    return clicked;
}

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
    SectionLabel(T("ANIMATION SYSTEM", "SISTEM ANIMASI"), state.customActive ? T("ACTIVE", "AKTIF") : T("STANDBY", "SIAGA"));
    bool changed = ImGui::Checkbox(T("Enable skin animation", "Aktifkan animasi skin"), &state.masterEnabled);
    ImGui::SameLine();
    ImGui::TextDisabled("%s", state.customActive ? T("ACTIVE", "AKTIF") : T("WAITING", "MENUNGGU"));
    if (changed) NotifySettingsChanged(callbacks);

    ImGui::Spacing();
    SectionLabel(T("LOCOMOTION CHANNELS", "JENIS GERAKAN"));
    changed = false;
    if (ImGui::BeginTable("##SkinAnimChannels", 2, ImGuiTableFlags_SizingStretchSame)) {
        ImGui::TableNextColumn(); changed |= ImGui::Checkbox("Walk", &state.redirectWalk);
        ImGui::TableNextColumn(); changed |= ImGui::Checkbox("Run", &state.redirectRun);
        ImGui::TableNextColumn(); changed |= ImGui::Checkbox("Sprint", &state.redirectSprint);
        ImGui::TableNextColumn(); changed |= ImGui::Checkbox("Idle", &state.redirectIdle);
        ImGui::EndTable();
    }
    if (changed) NotifySettingsChanged(callbacks);

    ImGui::Spacing();
    SectionLabel(T("DETECTED PLAYER", "KARAKTER TERDETEKSI"));
    ImGui::Separator();
    ImGui::Text(T("Model       %s", "Model       %s"), state.activeModelName.empty() ? "none" : state.activeModelName.c_str());
    ImGui::Text(T("Model ID    %d", "ID Model    %d"), state.activeModelIndex);
    ImGui::Text(T("IFP block   %s", "Blok IFP    %s"), state.activePrivateBlock.empty() ? "vanilla" : state.activePrivateBlock.c_str());
    ImGui::Text(T("Mapped      %u animations", "Terpetakan  %u animasi"), state.activeMappedAnims);
    if (!state.lastStatusMessage.empty()) {
        ImGui::Spacing();
        ImGui::TextWrapped("%s", state.lastStatusMessage.c_str());
    }
}

static void DrawCache(SkinAnimMenuState& state, const SkinAnimMenuCallbacks& callbacks) {
    bool changed = ImGui::Checkbox(T("Delete Prepared files after successful load", "Hapus file Prepared setelah berhasil dimuat"),
                                   &state.autoDeletePreparedAfterLoad);
    if (changed) NotifySettingsChanged(callbacks);

    ImGui::Spacing();
    SectionLabel(T("PREPARED CACHE", "CACHE PREPARED"));
    const std::string total = FormatBytes(state.cacheTotalBytes);
    ImGui::Text(T("Files: %u     Size: %s", "File: %u     Ukuran: %s"), state.cacheFileCount, total.c_str());

    ImGui::Spacing();
    if (ImGui::Button(T("Rescan IFP folder", "Pindai ulang folder IFP"), ImVec2(-1.0f, 38.0f))) {
        if (callbacks.onRescanIfps) callbacks.onRescanIfps();
    }
    if (ImGui::Button(T("Clear Prepared cache", "Bersihkan cache Prepared"), ImVec2(-1.0f, 38.0f))) {
        if (callbacks.onClearCache) callbacks.onClearCache();
    }

    ImGui::Spacing();
    SectionLabel(T("ANIMATION FILES", "FILE ANIMASI"));
    ImGui::SameLine();
    ImGui::TextDisabled(T("%zu found", "%zu ditemukan"), state.detectedIfpFiles.size());
    ImGui::BeginChild("##SkinAnimFileList", ImVec2(0.0f, 0.0f), true);
    if (state.detectedIfpFiles.empty()) {
        ImGui::TextDisabled("%s", T("No IFP files found in Animations.", "Tidak ada file IFP di folder Animations."));
    } else {
        for (const std::string& file : state.detectedIfpFiles)
            ImGui::BulletText("%s", file.c_str());
    }
    ImGui::EndChild();
}

static void DrawDiagnostics(SkinAnimMenuState& state, const SkinAnimMenuCallbacks& callbacks) {
    bool changed = ImGui::Checkbox(T("Verbose logging", "Log detail"), &state.verboseLogging);
    if (changed) NotifySettingsChanged(callbacks);

    ImGui::Spacing();
    SectionLabel(T("ANIMATION MEMORY", "MEMORI ANIMASI"));
    ImGui::Separator();
    DrawPoolMeter("Animation blocks", state.poolBlocksUsed, state.poolBlocksLimit);
    DrawPoolMeter("Animation entries", state.poolAnimsUsed, state.poolAnimsLimit);

    ImGui::Spacing();
    SectionLabel(T("LAST ANIMATION REDIRECT", "PENGALIHAN ANIMASI TERAKHIR"));
    ImGui::Separator();
    ImGui::Text(T("Group: %d    Animation ID: %d", "Grup: %d    ID Animasi: %d"),
                state.lastRedirectGroup, state.lastRedirectAnimId);
    ImGui::Text(T("Flags: 0x%X    Template: %s", "Flags: 0x%X    Templat: %s"),
                static_cast<unsigned>(state.lastRedirectFlags),
                state.lastRedirectTplOk ? "OK" : "not available");
    ImGui::Text(T("Loaded refs: %u", "Referensi dimuat: %u"), static_cast<unsigned>(state.probeRefs));

    ImGui::Spacing();
    if (ImGui::Button(T("Reload animation data", "Muat ulang data animasi"), ImVec2(-1.0f, 38.0f))) {
        if (callbacks.onForceReload) callbacks.onForceReload();
    }
    if (ImGui::Button(T("Clear plugin log", "Hapus log plugin"), ImVec2(-1.0f, 38.0f))) {
        if (callbacks.onClearLog) callbacks.onClearLog();
    }
    if (!state.lastStatusMessage.empty()) {
        ImGui::Spacing();
        ImGui::TextWrapped(T("Last status: %s", "Status terakhir: %s"), state.lastStatusMessage.c_str());
    }
}

static void DrawRunnerGlyph(ImDrawList* draw, const ImVec2& center, float radius, ImU32 color) {
    // Font-independent running-person glyph: head, torso, arms and legs.
    const float k = radius / 18.0f;
    const ImVec2 head(center.x + 4.0f*k, center.y - 11.0f*k);
    draw->AddCircleFilled(head, 3.0f*k, color, 12);
    const ImVec2 shoulder(center.x + 1.0f*k, center.y - 5.0f*k);
    const ImVec2 hip(center.x - 2.0f*k, center.y + 3.0f*k);
    draw->AddLine(shoulder, hip, color, 3.0f*k);
    draw->AddLine(ImVec2(center.x, center.y - 3.0f*k),
                  ImVec2(center.x + 10.0f*k, center.y - 7.0f*k), color, 2.7f*k);
    draw->AddLine(ImVec2(center.x - 1.0f*k, center.y - 2.0f*k),
                  ImVec2(center.x - 9.0f*k, center.y - 7.0f*k), color, 2.7f*k);
    draw->AddLine(hip, ImVec2(center.x + 8.0f*k, center.y + 10.0f*k), color, 3.0f*k);
    draw->AddLine(hip, ImVec2(center.x - 10.0f*k, center.y + 9.0f*k), color, 3.0f*k);
    draw->AddLine(ImVec2(center.x + 8.0f*k, center.y + 10.0f*k),
                  ImVec2(center.x + 13.0f*k, center.y + 10.0f*k), color, 2.5f*k);
    draw->AddLine(ImVec2(center.x - 10.0f*k, center.y + 9.0f*k),
                  ImVec2(center.x - 14.0f*k, center.y + 12.0f*k), color, 2.5f*k);
}

static void DrawFloatingButton(SkinAnimMenuState& state, float scale) {
    const ImVec2 display = ImGui::GetIO().DisplaySize;
    const float size = 54.0f * scale;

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
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.075f, 0.095f, 0.15f, 0.94f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.13f, 0.19f, 0.31f, 0.98f));
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.20f, 0.29f, 0.48f, 1.0f));
        ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, size * 0.5f);
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(0.0f, 0.0f));

        ImGui::SetCursorPos(ImVec2(0.0f, 0.0f));
        const bool clicked = ImGui::Button("##DamzRunnerIcon", ImVec2(size, size));
        const ImVec2 min = ImGui::GetItemRectMin();
        const ImVec2 max = ImGui::GetItemRectMax();
        const ImVec2 center((min.x + max.x) * 0.5f, (min.y + max.y) * 0.5f);
        ImDrawList* draw = ImGui::GetWindowDrawList();
        const ImU32 glyph = ImGui::GetColorU32(ImGuiCol_Text);
        DrawRunnerGlyph(draw, center, size * 0.40f, glyph);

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

void SetInterfaceLanguage(int language) {
    g_language = std::clamp(language, 0, 1);
}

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
    style.WindowPadding = ImVec2(15.0f, 13.0f);
    style.FramePadding = ImVec2(10.0f, 7.0f);
    style.ItemSpacing = ImVec2(9.0f, 8.0f);
    style.ItemInnerSpacing = ImVec2(7.0f, 6.0f);
    style.IndentSpacing = 17.0f;
    style.ScrollbarSize = 8.0f;

    ImVec4* colors = style.Colors;
    colors[ImGuiCol_Text] = ImVec4(0.93f, 0.95f, 0.99f, 1.0f);
    colors[ImGuiCol_TextDisabled] = ImVec4(0.52f, 0.57f, 0.67f, 1.0f);
    colors[ImGuiCol_WindowBg] = ImVec4(0.025f, 0.032f, 0.048f, 0.94f);
    colors[ImGuiCol_ChildBg] = ImVec4(0.075f, 0.090f, 0.125f, 0.42f);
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

    // Android may recreate/rotate the viewport while the plugin remains loaded.
    // Re-anchor the floating button and release any stale press from the old orientation.
    static ImVec2 previousDisplay(0.0f, 0.0f);
    if (previousDisplay.x > 0.0f && previousDisplay.y > 0.0f &&
        (previousDisplay.x != display.x || previousDisplay.y != display.y)) {
        ImGui::GetIO().AddMouseButtonEvent(0, false);
        state.toggleBtnX = 16.0f;
        state.toggleBtnY = std::clamp(display.y * 0.55f, 16.0f,
                                      std::max(16.0f, display.y - 68.0f * scale));
    }
    previousDisplay = display;

    if (state.menuOpen) {
        const float width = std::max(260.0f, std::min(display.x * 0.88f, 540.0f * scale));
        const float height = std::max(220.0f, std::min(display.y * 0.78f, 540.0f * scale));
        ImGui::SetNextWindowPos(ImVec2((display.x - width) * 0.5f,
                                      (display.y - height) * 0.5f), ImGuiCond_Always);
        ImGui::SetNextWindowSize(ImVec2(width, height), ImGuiCond_Always);

        const ImGuiWindowFlags flags =
            ImGuiWindowFlags_NoCollapse |
            ImGuiWindowFlags_NoSavedSettings |
            ImGuiWindowFlags_NoResize;

        ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 15.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(12.0f, 10.0f));
        if (ImGui::Begin(T("SKIN ANIMATION", "ANIMASI SKIN"), &state.menuOpen, flags)) {
            // Balanced action row: settings and save stay grouped on the right.
            const float actionWidth = ImGui::GetFrameHeight() + ImGui::CalcTextSize(T("SAVE", "SIMPAN")).x + 34.0f;
            ImGui::SetCursorPosX(std::max(ImGui::GetCursorPosX(),
                ImGui::GetWindowWidth() - actionWidth - 28.0f));
            if (DrawSettingsButton()) ImGui::OpenPopup("##DamzLanguageSettings");
            ImGui::SameLine(0.0f, 8.0f);
            if (ImGui::Button(T("Save", "Simpan"))) {
                if (callbacks.onSaveConfig) callbacks.onSaveConfig();
            }
            if (ImGui::BeginPopup("##DamzLanguageSettings")) {
                ImGui::TextUnformatted(T("Settings", "Pengaturan"));
                ImGui::Separator();
                ImGui::TextDisabled("%s", T("Interface language", "Bahasa antarmuka"));
                if (ImGui::Selectable("English", g_language == 0)) {
                    g_language = 0;
                    if (callbacks.onLanguageChanged) callbacks.onLanguageChanged(g_language);
                }
                if (ImGui::Selectable("Bahasa Indonesia", g_language == 1)) {
                    g_language = 1;
                    if (callbacks.onLanguageChanged) callbacks.onLanguageChanged(g_language);
                }
                ImGui::EndPopup();
            }

            ImGui::Spacing();
            ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 10.0f);
            ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.09f, 0.115f, 0.17f, 0.78f));
            if (ImGui::BeginChild("##PlayerSummary", ImVec2(0.0f, 66.0f), true,
                                  ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse)) {
                ImGui::TextDisabled("%s", T("CURRENT PLAYER", "KARAKTER SAAT INI"));
                ImGui::SameLine();
                ImGui::TextColored(state.customActive ? ImVec4(0.40f, 0.88f, 0.65f, 1.0f)
                                                       : ImVec4(0.86f, 0.70f, 0.36f, 1.0f),
                                   "%s", state.customActive ? T("ACTIVE", "AKTIF") : T("STANDBY", "SIAGA"));
                ImGui::Text("%s", state.activeModelName.empty() ? "—" : state.activeModelName.c_str());
                ImGui::SameLine();
                ImGui::TextDisabled("ID %d   •   %u %s", state.activeModelIndex,
                                    state.activeMappedAnims, T("mapped", "animasi"));
            }
            ImGui::EndChild();
            ImGui::PopStyleColor();
            ImGui::PopStyleVar();
            ImGui::Spacing();
            if (ImGui::BeginTabBar("##DamzSkinAnimTabs", ImGuiTabBarFlags_FittingPolicyScroll)) {
                if (ImGui::BeginTabItem(T("Modules", "Modul"))) {
                    DrawModules(state, callbacks);
                    ImGui::EndTabItem();
                }
                if (ImGui::BeginTabItem("Cache")) {
                    DrawCache(state, callbacks);
                    ImGui::EndTabItem();
                }
                if (ImGui::BeginTabItem(T("Diagnostics", "Diagnostik"))) {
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
