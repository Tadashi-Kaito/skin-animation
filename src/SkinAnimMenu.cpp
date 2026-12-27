#include "SkinAnimMenu.h"

#include "imgui.h"
#include <algorithm>
#include <cstdio>
#include <cmath>
#include <string>
#include <cctype>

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


static std::string SkinStem(const std::string& path) {
    const size_t slash = path.find_last_of("/\\");
    const size_t begin = slash == std::string::npos ? 0 : slash + 1;
    const size_t dot = path.find_last_of('.');
    return path.substr(begin, dot == std::string::npos || dot < begin ? std::string::npos : dot - begin);
}

static bool ContainsIgnoreCase(const std::string& value, const char* query) {
    if (!query || !query[0]) return true;
    std::string a = value;
    std::string b = query;
    std::transform(a.begin(), a.end(), a.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    std::transform(b.begin(), b.end(), b.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return a.find(b) != std::string::npos;
}

static void DrawSkinManager(SkinAnimMenuState& state, const SkinAnimMenuCallbacks& callbacks) {
    static char search[96] = {};
    SectionLabel(T("SKIN MANAGER", "PENGELOLA SKIN"),
                 T("Choose an IFP profile", "Pilih profil IFP"));
    ImGui::SetNextItemWidth(-1.0f);
    ImGui::InputTextWithHint("##SkinSearch", T("Search skin ID or name...", "Cari ID atau nama skin..."),
                             search, sizeof(search));
    ImGui::Spacing();

    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 9.0f);
    if (ImGui::BeginChild("##SkinManagerList", ImVec2(0.0f, 0.0f), true)) {
        if (state.detectedIfpFiles.empty()) {
            ImGui::TextDisabled("%s", T("No IFP files detected. Put matching files in Animations or Prepared.",
                                       "Belum ada file IFP. Letakkan file yang cocok di Animations atau Prepared."));
        } else {
            int shown = 0;
            for (const std::string& file : state.detectedIfpFiles) {
                const std::string stem = SkinStem(file);
                if (!ContainsIgnoreCase(stem, search) && !ContainsIgnoreCase(file, search)) continue;
                ++shown;
                const bool selected = state.selectedSkin == stem;
                ImGui::PushID(file.c_str());
                if (ImGui::Selectable(stem.c_str(), selected, ImGuiSelectableFlags_AllowDoubleClick,
                                      ImVec2(0.0f, 42.0f))) {
                    state.selectedSkin = stem;
                    if (callbacks.onSkinSelected) callbacks.onSkinSelected(stem);
                }
                ImGui::SameLine();
                ImGui::TextColored(ImVec4(0.35f, 0.86f, 0.62f, 1.0f), "%s",
                                   T("IFP AVAILABLE", "IFP TERSEDIA"));
                ImGui::TextDisabled("%s", file.c_str());
                ImGui::PopID();
                ImGui::Separator();
            }
            if (shown == 0)
                ImGui::TextDisabled("%s", T("No matching skin profile.", "Profil skin tidak ditemukan."));
        }
    }
    ImGui::EndChild();
    ImGui::PopStyleVar();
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

static void DrawFloatingButton(SkinAnimMenuState& state, float scale) {
    const ImVec2 display = ImGui::GetIO().DisplaySize;
    const ImVec2 size(68.0f * scale, 38.0f * scale);
    state.toggleBtnX = std::clamp(state.toggleBtnX, 4.0f, std::max(4.0f, display.x - size.x - 4.0f));
    state.toggleBtnY = std::clamp(state.toggleBtnY, 4.0f, std::max(4.0f, display.y - size.y - 4.0f));
    ImGui::SetNextWindowPos(ImVec2(state.toggleBtnX, state.toggleBtnY), ImGuiCond_Always);
    ImGui::SetNextWindowSize(size, ImGuiCond_Always);
    const ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoBackground |
        ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoNavFocus | ImGuiWindowFlags_NoFocusOnAppearing;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    if (ImGui::Begin("##DamzSkinAnimationButton", nullptr, flags)) {
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.075f, 0.095f, 0.15f, 0.96f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.13f, 0.19f, 0.31f, 0.99f));
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.20f, 0.29f, 0.48f, 1.0f));
        ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 12.0f * scale);
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(5.0f * scale, 4.0f * scale));
        ImGui::SetCursorPos(ImVec2(0.0f, 0.0f));
        const bool clicked = ImGui::Button("Anim", size);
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
    ImGuiIO& io = ImGui::GetIO();
    if (io.Fonts && io.Fonts->Fonts.Size == 1) {
        ImFont* roboto = io.Fonts->AddFontFromFileTTF("/system/fonts/Roboto-Regular.ttf", 17.0f * scale);
        if (roboto) io.FontDefault = roboto;
    }

    ImGuiStyle& s = ImGui::GetStyle();
    s.ScaleAllSizes(scale);
    s.Alpha = 1.0f;
    s.WindowRounding = 18.0f;
    s.ChildRounding = 14.0f;
    s.FrameRounding = 10.0f;
    s.PopupRounding = 12.0f;
    s.ScrollbarRounding = 8.0f;
    s.GrabRounding = 8.0f;
    s.WindowBorderSize = 1.0f;
    s.ChildBorderSize = 1.0f;
    s.FrameBorderSize = 1.0f;
    s.WindowPadding = ImVec2(16.0f, 14.0f);
    s.FramePadding = ImVec2(11.0f, 8.0f);
    s.ItemSpacing = ImVec2(9.0f, 9.0f);
    s.ItemInnerSpacing = ImVec2(7.0f, 6.0f);
    s.ScrollbarSize = 7.0f;

    ImVec4* c = s.Colors;
    c[ImGuiCol_Text]                 = ImVec4(0.91f, 0.95f, 0.98f, 1.00f);
    c[ImGuiCol_TextDisabled]         = ImVec4(0.48f, 0.57f, 0.66f, 1.00f);
    c[ImGuiCol_WindowBg]             = ImVec4(0.025f, 0.045f, 0.070f, 0.96f);
    c[ImGuiCol_ChildBg]              = ImVec4(0.055f, 0.085f, 0.120f, 0.72f);
    c[ImGuiCol_PopupBg]              = ImVec4(0.035f, 0.060f, 0.090f, 0.98f);
    c[ImGuiCol_Border]               = ImVec4(0.25f, 0.48f, 0.58f, 0.25f);
    c[ImGuiCol_BorderShadow]         = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_FrameBg]              = ImVec4(0.075f, 0.125f, 0.165f, 0.94f);
    c[ImGuiCol_FrameBgHovered]       = ImVec4(0.10f, 0.20f, 0.25f, 1.00f);
    c[ImGuiCol_FrameBgActive]        = ImVec4(0.10f, 0.25f, 0.30f, 1.00f);
    c[ImGuiCol_CheckMark]            = ImVec4(0.28f, 0.88f, 0.76f, 1.00f);
    c[ImGuiCol_SliderGrab]           = ImVec4(0.18f, 0.70f, 0.68f, 1.00f);
    c[ImGuiCol_SliderGrabActive]     = ImVec4(0.32f, 0.94f, 0.82f, 1.00f);
    c[ImGuiCol_Button]               = ImVec4(0.085f, 0.16f, 0.20f, 0.92f);
    c[ImGuiCol_ButtonHovered]        = ImVec4(0.10f, 0.28f, 0.31f, 1.00f);
    c[ImGuiCol_ButtonActive]         = ImVec4(0.12f, 0.38f, 0.39f, 1.00f);
    c[ImGuiCol_Header]               = ImVec4(0.08f, 0.23f, 0.25f, 0.76f);
    c[ImGuiCol_HeaderHovered]        = ImVec4(0.10f, 0.34f, 0.34f, 0.92f);
    c[ImGuiCol_HeaderActive]         = ImVec4(0.12f, 0.42f, 0.40f, 1.00f);
    c[ImGuiCol_Tab]                  = ImVec4(0.055f, 0.11f, 0.14f, 1.00f);
    c[ImGuiCol_TabHovered]           = ImVec4(0.10f, 0.30f, 0.31f, 1.00f);
    c[ImGuiCol_TabSelected]          = ImVec4(0.08f, 0.34f, 0.32f, 1.00f);
    c[ImGuiCol_TabDimmed]            = ImVec4(0.045f, 0.085f, 0.11f, 1.00f);
    c[ImGuiCol_TabDimmedSelected]    = ImVec4(0.07f, 0.22f, 0.22f, 1.00f);
    c[ImGuiCol_Separator]            = ImVec4(0.25f, 0.48f, 0.58f, 0.22f);
    c[ImGuiCol_SeparatorHovered]     = ImVec4(0.20f, 0.72f, 0.68f, 0.75f);
    c[ImGuiCol_SeparatorActive]      = ImVec4(0.30f, 0.92f, 0.80f, 1.00f);
    c[ImGuiCol_ScrollbarBg]          = ImVec4(0.015f, 0.03f, 0.045f, 0.30f);
    c[ImGuiCol_ScrollbarGrab]        = ImVec4(0.16f, 0.32f, 0.36f, 0.70f);
    c[ImGuiCol_ScrollbarGrabHovered] = ImVec4(0.20f, 0.52f, 0.53f, 0.90f);
    c[ImGuiCol_ScrollbarGrabActive]  = ImVec4(0.25f, 0.72f, 0.67f, 1.00f);
}

static void DrawNavItem(const char* label, int page, int& activePage, float width) {
    const bool active = activePage == page;
    if (active) {
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.10f, 0.39f, 0.36f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.12f, 0.45f, 0.41f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.90f, 1.0f, 0.97f, 1.0f));
    } else {
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.055f, 0.105f, 0.14f, 0.95f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.09f, 0.20f, 0.23f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.62f, 0.72f, 0.78f, 1.0f));
    }
    if (ImGui::Button(label, ImVec2(width, 38.0f))) activePage = page;
    ImGui::PopStyleColor(3);
}

void DrawSkinAnimMenu(SkinAnimMenuState& state, const SkinAnimMenuCallbacks& callbacks) {
    const float scale = std::clamp(state.uiScale, 0.85f, 1.20f);
    const ImVec2 display = ImGui::GetIO().DisplaySize;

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
        const float width = std::max(270.0f, std::min(display.x * 0.91f, 570.0f * scale));
        const float height = std::max(250.0f, std::min(display.y * 0.84f, 610.0f * scale));
        ImGui::SetNextWindowPos(ImVec2((display.x - width) * 0.5f, (display.y - height) * 0.5f), ImGuiCond_Always);
        ImGui::SetNextWindowSize(ImVec2(width, height), ImGuiCond_Always);
        const ImGuiWindowFlags flags = ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings |
                                       ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoTitleBar;

        ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 18.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(14.0f, 13.0f));
        ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.22f, 0.62f, 0.62f, 0.40f));
        if (ImGui::Begin("##DamzSkinAnimationPanel", &state.menuOpen, flags)) {
            static int activePage = 0;
            const float avail = ImGui::GetContentRegionAvail().x;

            // Header: compact brandless title area with a clear state indicator.
            ImGui::TextColored(ImVec4(0.35f, 0.91f, 0.79f, 1.0f), "%s",
                               T("SKIN ANIMATION", "ANIMASI SKIN"));
            ImGui::SameLine();
            ImGui::TextDisabled(" / %s", T("MANAGER", "PENGELOLA"));
            ImGui::SameLine(avail - 27.0f);
            if (ImGui::SmallButton("X")) state.menuOpen = false;
            ImGui::TextDisabled("%s", T("Manage per-skin animation profiles", "Kelola profil animasi setiap skin"));
            ImGui::Spacing();

            // Current player card.
            ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.07f, 0.15f, 0.17f, 0.90f));
            ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 12.0f);
            if (ImGui::BeginChild("##PlayerSummary", ImVec2(0.0f, 67.0f), true,
                                  ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse)) {
                ImGui::TextDisabled("%s", T("CURRENT PLAYER", "KARAKTER SAAT INI"));
                ImGui::SameLine();
                ImGui::TextColored(state.customActive ? ImVec4(0.30f, 0.91f, 0.68f, 1.0f)
                                                       : ImVec4(0.91f, 0.69f, 0.34f, 1.0f),
                                   "%s", state.customActive ? T("● ACTIVE", "● AKTIF") : T("● STANDBY", "● SIAGA"));
                ImGui::Text("%s", state.activeModelName.empty() ? "—" : state.activeModelName.c_str());
                ImGui::SameLine();
                ImGui::TextDisabled("ID %d  |  %u %s", state.activeModelIndex,
                                    state.activeMappedAnims, T("animations", "animasi"));
            }
            ImGui::EndChild();
            ImGui::PopStyleVar();
            ImGui::PopStyleColor();

            ImGui::Spacing();
            // Full-width segmented navigation; selected state is visually distinct.
            const float gap = 6.0f;
            const float navW = (ImGui::GetContentRegionAvail().x - gap * 2.0f) / 3.0f;
            DrawNavItem(T("SKINS", "SKIN"), 0, activePage, navW);
            ImGui::SameLine(0.0f, gap);
            DrawNavItem(T("MODULES", "MODUL"), 1, activePage, navW);
            ImGui::SameLine(0.0f, gap);
            DrawNavItem("CACHE", 2, activePage, navW);

            ImGui::Spacing();
            ImGui::Separator();
            ImGui::Spacing();

            if (ImGui::BeginChild("##MainPageBody", ImVec2(0.0f, -55.0f), false)) {
                if (activePage == 0) {
                    DrawSkinManager(state, callbacks);
                } else if (activePage == 1) {
                    DrawModules(state, callbacks);
                } else {
                    DrawCache(state, callbacks);
                }
            }
            ImGui::EndChild();

            // Settings and save are kept in a slim footer instead of crowding the tabs.
            ImGui::Spacing();
            ImGui::Separator();
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.06f, 0.13f, 0.16f, 0.96f));
            if (DrawSettingsButton()) ImGui::OpenPopup("##DamzLanguageSettings");
            ImGui::SameLine();
            ImGui::TextDisabled("%s", T("LANGUAGE", "BAHASA"));
            ImGui::SameLine();
            if (ImGui::SmallButton(g_language == 0 ? "English" : "Indonesia")) {
                ImGui::OpenPopup("##DamzLanguageSettings");
            }
            ImGui::SameLine();
            const float saveW = 92.0f;
            ImGui::SetCursorPosX(std::max(ImGui::GetCursorPosX(), ImGui::GetWindowContentRegionMax().x - saveW));
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.10f, 0.42f, 0.37f, 1.0f));
            if (ImGui::Button(T("SAVE", "SIMPAN"), ImVec2(saveW, 32.0f))) {
                if (callbacks.onSaveConfig) callbacks.onSaveConfig();
            }
            ImGui::PopStyleColor();
            ImGui::PopStyleColor();

            if (ImGui::BeginPopup("##DamzLanguageSettings")) {
                ImGui::TextUnformatted(T("Interface language", "Bahasa antarmuka"));
                ImGui::Separator();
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
        }
        ImGui::End();
        ImGui::PopStyleColor();
        ImGui::PopStyleVar(2);
    }

    DrawFloatingButton(state, scale);
}

} // namespace damz::ui
