#include "SkinAnimMenu.h"

#include "imgui.h"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <string>

namespace damz::ui {
namespace {

static int g_language = 0; // 0 = English, 1 = Bahasa Indonesia

static const char* T(const char* english, const char* indonesian) {
    return g_language == 1 ? indonesian : english;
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
    std::transform(a.begin(), a.end(), a.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    std::transform(b.begin(), b.end(), b.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return a.find(b) != std::string::npos;
}

// Touch-first card button. The complete card is the hit target; text and status
// are drawn separately so labels never shrink the tappable area.
static bool DrawCard(const char* id, const char* title, const char* subtitle,
                     const char* status, bool active, ImVec2 size) {
    ImGui::PushID(id);
    const ImVec4 normal = active ? ImVec4(0.075f, 0.30f, 0.28f, 1.0f)
                                 : ImVec4(0.065f, 0.105f, 0.14f, 0.98f);
    const ImVec4 hover = active ? ImVec4(0.09f, 0.38f, 0.34f, 1.0f)
                                : ImVec4(0.095f, 0.17f, 0.21f, 1.0f);
    ImGui::PushStyleColor(ImGuiCol_Button, normal);
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, hover);
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.12f, 0.43f, 0.39f, 1.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 13.0f);
    const bool pressed = ImGui::Button("##card", size);
    const ImVec2 p = ImGui::GetItemRectMin();
    const ImVec2 q = ImGui::GetItemRectMax();
    ImDrawList* draw = ImGui::GetWindowDrawList();

    const ImU32 titleColor = ImGui::GetColorU32(ImGuiCol_Text);
    const ImU32 subColor = ImGui::GetColorU32(ImGuiCol_TextDisabled);
    const ImU32 accentColor = ImGui::GetColorU32(active ? ImVec4(0.35f, 0.95f, 0.78f, 1.0f)
                                                         : ImVec4(0.27f, 0.46f, 0.53f, 1.0f));
    draw->AddRectFilled(ImVec2(p.x + 1.0f, p.y + 10.0f),
                        ImVec2(p.x + 4.0f, q.y - 10.0f), accentColor, 2.0f);
    draw->AddText(ImVec2(p.x + 14.0f, p.y + 11.0f), titleColor, title ? title : "");
    if (subtitle && subtitle[0])
        draw->AddText(ImVec2(p.x + 14.0f, p.y + 34.0f), subColor, subtitle);
    if (status && status[0]) {
        const ImVec2 statusSize = ImGui::CalcTextSize(status);
        draw->AddText(ImVec2(q.x - statusSize.x - 12.0f, p.y + 12.0f), accentColor, status);
    }

    ImGui::PopStyleVar();
    ImGui::PopStyleColor(3);
    ImGui::PopID();
    return pressed;
}

static void DrawPageHeading(const char* title, const char* detail) {
    ImGui::TextUnformatted(title);
    if (detail && detail[0]) ImGui::TextDisabled("%s", detail);
    ImGui::Spacing();
}

static void DrawSkinManager(SkinAnimMenuState& state,
                            const SkinAnimMenuCallbacks& callbacks) {
    static char search[96] = {};
    DrawPageHeading(T("Choose a skin profile", "Pilih profil skin"),
                    T("Search by IFP filename or skin ID", "Cari berdasarkan nama file IFP atau ID skin"));

    ImGui::SetNextItemWidth(-1.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(13.0f, 12.0f));
    ImGui::InputTextWithHint("##SkinSearch",
        T("Type skin ID or IFP name...", "Ketik ID skin atau nama IFP..."),
        search, sizeof(search));
    ImGui::PopStyleVar();
    ImGui::Spacing();

    const std::string selected = state.selectedSkin.empty()
        ? T("No profile selected", "Belum ada profil dipilih")
        : state.selectedSkin;
    const bool selectedFound = std::any_of(state.detectedIfpFiles.begin(),
        state.detectedIfpFiles.end(), [&](const std::string& file) {
            return SkinStem(file) == state.selectedSkin;
        });

    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.07f, 0.16f, 0.17f, 0.92f));
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 13.0f);
    if (ImGui::BeginChild("##SelectedProfileCard", ImVec2(0.0f, 72.0f), true,
                          ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse)) {
        ImGui::TextDisabled("%s", T("SELECTED PROFILE", "PROFIL TERPILIH"));
        ImGui::SameLine();
        ImGui::TextColored(selectedFound ? ImVec4(0.34f, 0.94f, 0.72f, 1.0f)
                                         : ImVec4(0.92f, 0.70f, 0.34f, 1.0f),
                           "%s", selectedFound ? T("IFP READY", "IFP TERSEDIA")
                                               : T("NOT IN SCAN", "TIDAK DITEMUKAN"));
        ImGui::Text("%s", selected.c_str());
    }
    ImGui::EndChild();
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();

    ImGui::Spacing();
    ImGui::TextDisabled(T("%zu IFP FILES FOUND", "%zu FILE IFP DITEMUKAN"),
                        state.detectedIfpFiles.size());
    ImGui::Spacing();

    if (ImGui::BeginChild("##SkinProfileGrid", ImVec2(0.0f, 0.0f), false)) {
        if (state.detectedIfpFiles.empty()) {
            ImGui::TextWrapped("%s", T(
                "No IFP files detected yet. Keep original files in Animations; Prepared is used for processed files.",
                "Belum ada file IFP yang terdeteksi. Simpan file asli di Animations; Prepared digunakan untuk file yang sudah diproses."));
        } else {
            const float gap = 8.0f;
            const float cardWidth = (ImGui::GetContentRegionAvail().x - gap) * 0.5f;
            int shown = 0;
            if (ImGui::BeginTable("##SkinCards", 2,
                                  ImGuiTableFlags_SizingStretchSame | ImGuiTableFlags_NoPadOuterX)) {
                for (const std::string& file : state.detectedIfpFiles) {
                    const std::string stem = SkinStem(file);
                    if (!ContainsIgnoreCase(stem, search) &&
                        !ContainsIgnoreCase(file, search)) continue;

                    ImGui::TableNextColumn();
                    const bool selectedCard = state.selectedSkin == stem;
                    const std::string cardId = file + "#" + std::to_string(shown);
                    const char* subtitle = T("Custom animation profile", "Profil animasi kustom");
                    if (DrawCard(cardId.c_str(), stem.c_str(), subtitle,
                                 T("IFP READY", "TERSEDIA"), selectedCard,
                                 ImVec2(cardWidth, 76.0f))) {
                        state.selectedSkin = stem;
                        if (callbacks.onSkinSelected) callbacks.onSkinSelected(stem);
                    }
                    ++shown;
                }
                ImGui::EndTable();
            }
            if (shown == 0)
                ImGui::TextDisabled("%s", T("No matching profile. Try another ID or name.",
                                           "Profil tidak ditemukan. Coba ID atau nama lain."));
        }
    }
    ImGui::EndChild();
}

static void DrawToggleCard(const char* id, const char* title, const char* detail,
                           bool& value, float width,
                           const SkinAnimMenuCallbacks& callbacks) {
    if (DrawCard(id, title, detail,
                 value ? T("ON", "AKTIF") : T("OFF", "MATI"),
                 value, ImVec2(width, 76.0f))) {
        value = !value;
        NotifySettingsChanged(callbacks);
    }
}

static void DrawModules(SkinAnimMenuState& state,
                        const SkinAnimMenuCallbacks& callbacks) {
    DrawPageHeading(T("Animation controls", "Kontrol animasi"),
                    T("Tap a card to enable or disable each feature", "Ketuk kartu untuk mengaktifkan atau menonaktifkan fitur"));

    if (DrawCard("master", T("SKIN ANIMATION SYSTEM", "SISTEM ANIMASI SKIN"),
                 T("Master switch for all custom animation redirects", "Saklar utama seluruh pengalihan animasi kustom"),
                 state.masterEnabled ? T("ENABLED", "AKTIF") : T("DISABLED", "NONAKTIF"),
                 state.masterEnabled, ImVec2(-1.0f, 82.0f))) {
        state.masterEnabled = !state.masterEnabled;
        NotifySettingsChanged(callbacks);
    }

    ImGui::Spacing();
    ImGui::TextDisabled("%s", T("ANIMATION TYPES", "JENIS ANIMASI"));
    const float gap = 8.0f;
    const float width = (ImGui::GetContentRegionAvail().x - gap) * 0.5f;
    if (ImGui::BeginTable("##AnimationTypeCards", 2,
                          ImGuiTableFlags_SizingStretchSame | ImGuiTableFlags_NoPadOuterX)) {
        ImGui::TableNextColumn();
        DrawToggleCard("walk", "WALK", T("Walking animation", "Animasi berjalan"),
                       state.redirectWalk, width, callbacks);
        ImGui::TableNextColumn();
        DrawToggleCard("run", "RUN", T("Running animation", "Animasi berlari"),
                       state.redirectRun, width, callbacks);
        ImGui::TableNextColumn();
        DrawToggleCard("sprint", "SPRINT", T("Fast running animation", "Animasi berlari cepat"),
                       state.redirectSprint, width, callbacks);
        ImGui::TableNextColumn();
        DrawToggleCard("idle", "IDLE", T("Standing / idle animation", "Animasi diam"),
                       state.redirectIdle, width, callbacks);
        ImGui::EndTable();
    }

    ImGui::Spacing();
    ImGui::TextDisabled("%s", T("LIVE PLAYER STATUS", "STATUS KARAKTER"));
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.055f, 0.09f, 0.12f, 0.92f));
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 12.0f);
    if (ImGui::BeginChild("##LivePlayerInfo", ImVec2(0.0f, 104.0f), true)) {
        ImGui::Text("%s", state.activeModelName.empty() ? "—" : state.activeModelName.c_str());
        ImGui::TextDisabled(T("Model ID: %d", "ID Model: %d"), state.activeModelIndex);
        ImGui::TextDisabled(T("Active IFP block: %s",
                              "Blok IFP aktif: %s"),
                            state.activePrivateBlock.empty() ? "vanilla" : state.activePrivateBlock.c_str());
        ImGui::TextDisabled(T("%u mapped animations", "%u animasi terpetakan"),
                            state.activeMappedAnims);
    }
    ImGui::EndChild();
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();

    if (!state.lastStatusMessage.empty()) {
        ImGui::Spacing();
        ImGui::TextWrapped("%s", state.lastStatusMessage.c_str());
    }
}

static void DrawCache(SkinAnimMenuState& state) {
    DrawPageHeading(T("Animation files", "File animasi"),
                    T("Overview of files detected by the plugin", "Ringkasan file yang terdeteksi plugin"));

    const float gap = 8.0f;
    const float width = (ImGui::GetContentRegionAvail().x - gap) * 0.5f;
    if (ImGui::BeginTable("##CacheStats", 2,
                          ImGuiTableFlags_SizingStretchSame | ImGuiTableFlags_NoPadOuterX)) {
        ImGui::TableNextColumn();
        const std::string count = std::to_string(state.cacheFileCount);
        DrawCard("cache-count", T("PREPARED FILES", "FILE PREPARED"),
                 count.c_str(), nullptr, false, ImVec2(width, 76.0f));
        ImGui::TableNextColumn();
        const std::string bytes = FormatBytes(state.cacheTotalBytes);
        DrawCard("cache-size", T("CACHE SIZE", "UKURAN CACHE"),
                 bytes.c_str(), nullptr, false, ImVec2(width, 76.0f));
        ImGui::EndTable();
    }

    ImGui::Spacing();
    ImGui::TextDisabled(T("%zu DETECTED IFP PROFILES", "%zu PROFIL IFP TERDETEKSI"),
                        state.detectedIfpFiles.size());
    ImGui::Spacing();

    if (ImGui::BeginChild("##CacheFileList", ImVec2(0.0f, 0.0f), false)) {
        if (state.detectedIfpFiles.empty()) {
            ImGui::TextDisabled("%s", T("No IFP files found.", "Tidak ada file IFP ditemukan."));
        } else {
            for (size_t i = 0; i < state.detectedIfpFiles.size(); ++i) {
                const std::string stem = SkinStem(state.detectedIfpFiles[i]);
                ImGui::PushID(static_cast<int>(i));
                ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.06f, 0.10f, 0.13f, 0.86f));
                ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 9.0f);
                if (ImGui::BeginChild("##FileRow", ImVec2(0.0f, 52.0f), true,
                                      ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse)) {
                    ImGui::Text("%s", stem.c_str());
                    ImGui::TextDisabled("%s", state.detectedIfpFiles[i].c_str());
                }
                ImGui::EndChild();
                ImGui::PopStyleVar();
                ImGui::PopStyleColor();
                ImGui::PopID();
                ImGui::Spacing();
            }
        }
    }
    ImGui::EndChild();
}

static void DrawSettings(SkinAnimMenuState& state,
                         const SkinAnimMenuCallbacks& callbacks) {
    DrawPageHeading(T("Preferences", "Pengaturan"),
                    T("Configure the menu and file handling", "Atur tampilan menu dan pengelolaan file"));

    ImGui::TextDisabled("%s", T("INTERFACE LANGUAGE", "BAHASA ANTARMUKA"));
    const float gap = 8.0f;
    const float width = (ImGui::GetContentRegionAvail().x - gap) * 0.5f;
    if (ImGui::BeginTable("##LanguageCards", 2,
                          ImGuiTableFlags_SizingStretchSame | ImGuiTableFlags_NoPadOuterX)) {
        ImGui::TableNextColumn();
        if (DrawCard("lang-en", "ENGLISH", T("Interface language", "Bahasa antarmuka"),
                     g_language == 0 ? T("SELECTED", "DIPILIH") : "",
                     g_language == 0, ImVec2(width, 72.0f))) {
            g_language = 0;
            if (callbacks.onLanguageChanged) callbacks.onLanguageChanged(g_language);
        }
        ImGui::TableNextColumn();
        if (DrawCard("lang-id", "INDONESIA", T("Bahasa Indonesia", "Bahasa Indonesia"),
                     g_language == 1 ? T("SELECTED", "DIPILIH") : "",
                     g_language == 1, ImVec2(width, 72.0f))) {
            g_language = 1;
            if (callbacks.onLanguageChanged) callbacks.onLanguageChanged(g_language);
        }
        ImGui::EndTable();
    }

    ImGui::Spacing();
    ImGui::TextDisabled("%s", T("FILE MANAGEMENT", "PENGELOLAAN FILE"));
    DrawToggleCard("autodelete",
        T("CLEAN PREPARED AFTER LOAD", "BERSIHKAN PREPARED SETELAH DIMUAT"),
        T("Remove processed files only after a successful read",
          "Hapus file hasil proses hanya setelah berhasil dibaca"),
        state.autoDeletePreparedAfterLoad,
        ImGui::GetContentRegionAvail().x, callbacks);

    ImGui::Spacing();
    ImGui::TextWrapped("%s", T(
        "Original IFP files stay in Animations. Prepared is reserved for processed copies.",
        "File IFP asli tetap berada di Animations. Folder Prepared khusus untuk salinan hasil proses."));
}

static void DrawFloatingButton(SkinAnimMenuState& state, float scale) {
    const ImVec2 display = ImGui::GetIO().DisplaySize;
    const ImVec2 size(72.0f * scale, 42.0f * scale);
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
    s.FrameRounding = 12.0f;
    s.PopupRounding = 13.0f;
    s.ScrollbarRounding = 9.0f;
    s.GrabRounding = 9.0f;
    s.WindowBorderSize = 1.0f;
    s.ChildBorderSize = 1.0f;
    s.FrameBorderSize = 0.0f;
    s.WindowPadding = ImVec2(16.0f, 14.0f);
    s.FramePadding = ImVec2(12.0f, 10.0f);
    s.ItemSpacing = ImVec2(9.0f, 10.0f);
    s.ItemInnerSpacing = ImVec2(8.0f, 7.0f);
    s.ScrollbarSize = 8.0f;

    ImVec4* c = s.Colors;
    c[ImGuiCol_Text]                 = ImVec4(0.92f, 0.96f, 0.98f, 1.00f);
    c[ImGuiCol_TextDisabled]         = ImVec4(0.53f, 0.63f, 0.69f, 1.00f);
    c[ImGuiCol_WindowBg]             = ImVec4(0.025f, 0.045f, 0.070f, 0.97f);
    c[ImGuiCol_ChildBg]              = ImVec4(0.055f, 0.085f, 0.120f, 0.78f);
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

void DrawSkinAnimMenu(SkinAnimMenuState& state, const SkinAnimMenuCallbacks& callbacks) {
    const float scale = std::clamp(state.uiScale, 0.85f, 1.20f);
    const ImVec2 display = ImGui::GetIO().DisplaySize;

    static ImVec2 previousDisplay(0.0f, 0.0f);
    if (previousDisplay.x > 0.0f && previousDisplay.y > 0.0f &&
        (previousDisplay.x != display.x || previousDisplay.y != display.y)) {
        ImGui::GetIO().AddMouseButtonEvent(0, false);
        state.toggleBtnX = 16.0f;
        state.toggleBtnY = std::clamp(display.y * 0.55f, 16.0f,
                                      std::max(16.0f, display.y - 72.0f * scale));
    }
    previousDisplay = display;

    if (state.menuOpen) {
        const float width = std::max(280.0f, std::min(display.x * 0.93f, 620.0f * scale));
        const float height = std::max(280.0f, std::min(display.y * 0.88f, 700.0f * scale));
        ImGui::SetNextWindowPos(ImVec2((display.x - width) * 0.5f,
                                       (display.y - height) * 0.5f), ImGuiCond_Always);
        ImGui::SetNextWindowSize(ImVec2(width, height), ImGuiCond_Always);
        const ImGuiWindowFlags flags = ImGuiWindowFlags_NoCollapse |
            ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoResize |
            ImGuiWindowFlags_NoTitleBar;

        ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 18.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(14.0f, 13.0f));
        ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.22f, 0.62f, 0.62f, 0.40f));
        if (ImGui::Begin("##DamzSkinAnimationPanel", &state.menuOpen, flags)) {
            static int activePage = 0;
            const float contentWidth = ImGui::GetContentRegionAvail().x;

            ImGui::TextColored(ImVec4(0.35f, 0.91f, 0.79f, 1.0f), "%s",
                               T("SKIN ANIMATION", "ANIMASI SKIN"));
            ImGui::SameLine();
            ImGui::TextDisabled("/ %s", T("MANAGER", "PENGELOLA"));
            ImGui::SameLine(contentWidth - 25.0f);
            if (ImGui::SmallButton("X")) state.menuOpen = false;
            ImGui::TextDisabled("%s", T("Touch-friendly profile control center",
                                        "Pusat kontrol profil yang ramah sentuhan"));

            ImGui::Spacing();
            ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.07f, 0.15f, 0.17f, 0.92f));
            ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 13.0f);
            if (ImGui::BeginChild("##PlayerSummary", ImVec2(0.0f, 70.0f), true,
                                  ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse)) {
                ImGui::TextDisabled("%s", T("CURRENT PLAYER", "KARAKTER SAAT INI"));
                ImGui::SameLine();
                ImGui::TextColored(state.customActive ? ImVec4(0.30f, 0.91f, 0.68f, 1.0f)
                                                       : ImVec4(0.91f, 0.69f, 0.34f, 1.0f),
                                   "%s", state.customActive ? T("ACTIVE", "AKTIF")
                                                           : T("STANDBY", "SIAGA"));
                ImGui::Text("%s", state.activeModelName.empty() ? "—" : state.activeModelName.c_str());
                ImGui::SameLine();
                ImGui::TextDisabled("ID %d  ·  %u %s", state.activeModelIndex,
                                    state.activeMappedAnims, T("anims", "animasi"));
            }
            ImGui::EndChild();
            ImGui::PopStyleVar();
            ImGui::PopStyleColor();

            ImGui::Spacing();
            // Four large section cards replace the old narrow text tabs.
            const float navGap = 8.0f;
            const float navWidth = (ImGui::GetContentRegionAvail().x - navGap) * 0.5f;
            if (ImGui::BeginTable("##MainNavigation", 2,
                                  ImGuiTableFlags_SizingStretchSame | ImGuiTableFlags_NoPadOuterX)) {
                ImGui::TableNextColumn();
                if (DrawCard("nav-skins", T("SKIN PROFILES", "PROFIL SKIN"),
                             T("Search and choose IFP", "Cari dan pilih IFP"),
                             activePage == 0 ? T("OPEN", "DIBUKA") : "",
                             activePage == 0, ImVec2(navWidth, 54.0f))) activePage = 0;
                ImGui::TableNextColumn();
                if (DrawCard("nav-modules", T("ANIMATIONS", "ANIMASI"),
                             T("Control movement types", "Atur jenis gerakan"),
                             activePage == 1 ? T("OPEN", "DIBUKA") : "",
                             activePage == 1, ImVec2(navWidth, 54.0f))) activePage = 1;
                ImGui::TableNextColumn();
                if (DrawCard("nav-cache", "FILE CACHE", T("View detected IFP files", "Lihat file IFP terdeteksi"),
                             activePage == 2 ? T("OPEN", "DIBUKA") : "",
                             activePage == 2, ImVec2(navWidth, 54.0f))) activePage = 2;
                ImGui::TableNextColumn();
                if (DrawCard("nav-settings", T("SETTINGS", "PENGATURAN"),
                             T("Language and file options", "Bahasa dan opsi file"),
                             activePage == 3 ? T("OPEN", "DIBUKA") : "",
                             activePage == 3, ImVec2(navWidth, 54.0f))) activePage = 3;
                ImGui::EndTable();
            }

            ImGui::Spacing();
            ImGui::Separator();
            ImGui::Spacing();

            if (ImGui::BeginChild("##MainPageBody", ImVec2(0.0f, -51.0f), false)) {
                if (activePage == 0) {
                    DrawSkinManager(state, callbacks);
                } else if (activePage == 1) {
                    DrawModules(state, callbacks);
                } else if (activePage == 2) {
                    DrawCache(state);
                } else {
                    DrawSettings(state, callbacks);
                }
            }
            ImGui::EndChild();

            ImGui::Spacing();
            ImGui::Separator();
            ImGui::Spacing();
            const float saveWidth = 106.0f;
            ImGui::TextDisabled("%s", T("SETTINGS ARE SAVED", "PENGATURAN TERSIMPAN"));
            ImGui::SameLine();
            ImGui::SetCursorPosX(std::max(ImGui::GetCursorPosX(),
                ImGui::GetWindowContentRegionMax().x - saveWidth));
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.10f, 0.42f, 0.37f, 1.0f));
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.13f, 0.52f, 0.45f, 1.0f));
            if (ImGui::Button(T("SAVE", "SIMPAN"), ImVec2(saveWidth, 34.0f))) {
                if (callbacks.onSaveConfig) callbacks.onSaveConfig();
            }
            ImGui::PopStyleColor(2);
        }
        ImGui::End();
        ImGui::PopStyleColor();
        ImGui::PopStyleVar(2);
    }

    DrawFloatingButton(state, scale);
}

} // namespace damz::ui
