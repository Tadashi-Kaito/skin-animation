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
    const ImVec4 normal = active ? ImVec4(0.105f, 0.085f, 0.145f, 1.0f)
                                 : ImVec4(0.075f, 0.075f, 0.09f, 1.0f);
    const ImVec4 hover = active ? ImVec4(0.145f, 0.115f, 0.195f, 1.0f)
                                : ImVec4(0.115f, 0.11f, 0.135f, 1.0f);
    ImGui::PushStyleColor(ImGuiCol_Button, normal);
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, hover);
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.18f, 0.14f, 0.24f, 1.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 8.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(14.0f, 10.0f));
    const bool pressed = ImGui::Button("##row", size);
    const ImVec2 p = ImGui::GetItemRectMin();
    const ImVec2 q = ImGui::GetItemRectMax();
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const ImU32 border = ImGui::GetColorU32(active
        ? ImVec4(0.48f, 0.35f, 0.68f, 0.9f)
        : ImVec4(0.19f, 0.19f, 0.23f, 1.0f));
    draw->AddRect(p, q, border, 8.0f, 0, 1.0f);
    if (active) {
        draw->AddRectFilled(ImVec2(p.x + 1.0f, p.y + 9.0f),
                            ImVec2(p.x + 3.0f, q.y - 9.0f),
                            ImGui::GetColorU32(ImVec4(0.70f, 0.53f, 0.96f, 1.0f)), 2.0f);
    }
    const float textRight = status && status[0] ? q.x - 110.0f : q.x - 12.0f;
    draw->PushClipRect(ImVec2(p.x + 12.0f, p.y + 3.0f),
                       ImVec2(textRight, q.y - 3.0f), true);
    draw->AddText(ImVec2(p.x + 15.0f, p.y + 11.0f),
                  ImGui::GetColorU32(ImGuiCol_Text), title ? title : "");
    if (subtitle && subtitle[0]) {
        draw->AddText(ImVec2(p.x + 15.0f, p.y + 35.0f),
                      ImGui::GetColorU32(ImGuiCol_TextDisabled), subtitle);
    }
    draw->PopClipRect();
    if (status && status[0]) {
        const ImVec2 statusSize = ImGui::CalcTextSize(status);
        const float pillW = statusSize.x + 18.0f;
        const ImVec2 pillMin(q.x - pillW - 13.0f, p.y + (q.y - p.y - 25.0f) * 0.5f);
        const ImVec2 pillMax(q.x - 13.0f, pillMin.y + 25.0f);
        draw->AddRectFilled(pillMin, pillMax,
            ImGui::GetColorU32(active ? ImVec4(0.22f, 0.16f, 0.31f, 1.0f)
                                      : ImVec4(0.12f, 0.12f, 0.15f, 1.0f)), 6.0f);
        draw->AddText(ImVec2(pillMin.x + 9.0f, pillMin.y + 5.0f),
            ImGui::GetColorU32(active ? ImVec4(0.82f, 0.70f, 1.0f, 1.0f)
                                      : ImVec4(0.65f, 0.64f, 0.70f, 1.0f)), status);
    }
    ImGui::PopStyleVar(2);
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

    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.105f, 0.09f, 0.13f, 1.0f));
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

    {
        if (state.detectedIfpFiles.empty()) {
            ImGui::TextWrapped("%s", T(
                "No IFP files detected yet. Keep original files in Animations; Prepared is used for processed files.",
                "Belum ada file IFP yang terdeteksi. Simpan file asli di Animations; Prepared digunakan untuk file yang sudah diproses."));
        } else {
            int shown = 0;
            for (const std::string& file : state.detectedIfpFiles) {
                const std::string stem = SkinStem(file);
                if (!ContainsIgnoreCase(stem, search) &&
                    !ContainsIgnoreCase(file, search)) continue;

                const bool selectedCard = state.selectedSkin == stem;
                const std::string cardId = file + "#" + std::to_string(shown);
                const char* subtitle = T("Custom animation profile", "Profil animasi kustom");
                if (DrawCard(cardId.c_str(), stem.c_str(), subtitle,
                             T("IFP READY", "TERSEDIA"), selectedCard,
                             ImVec2(-1.0f, 72.0f))) {
                    state.selectedSkin = stem;
                    if (callbacks.onSkinSelected) callbacks.onSkinSelected(stem);
                }
                ImGui::Spacing();
                ++shown;
            }
            if (shown == 0)
                ImGui::TextDisabled("%s", T("No matching profile. Try another ID or name.",
                                           "Profil tidak ditemukan. Coba ID atau nama lain."));
        }
    }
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
    DrawToggleCard("walk", "WALK", T("Walking animation", "Animasi berjalan"),
                   state.redirectWalk, ImGui::GetContentRegionAvail().x, callbacks);
    ImGui::Spacing();
    DrawToggleCard("run", "RUN", T("Running animation", "Animasi berlari"),
                   state.redirectRun, ImGui::GetContentRegionAvail().x, callbacks);
    ImGui::Spacing();
    DrawToggleCard("sprint", "SPRINT", T("Fast running animation", "Animasi berlari cepat"),
                   state.redirectSprint, ImGui::GetContentRegionAvail().x, callbacks);
    ImGui::Spacing();
    DrawToggleCard("idle", "IDLE", T("Standing / idle animation", "Animasi diam"),
                   state.redirectIdle, ImGui::GetContentRegionAvail().x, callbacks);

    ImGui::Spacing();
    ImGui::TextDisabled("%s", T("LIVE PLAYER STATUS", "STATUS KARAKTER"));
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.075f, 0.075f, 0.09f, 1.0f));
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

    const std::string count = std::to_string(state.cacheFileCount);
    DrawCard("cache-count", T("PREPARED FILES", "FILE PREPARED"),
             count.c_str(), T("Processed animation files", "File animasi hasil proses"),
             false, ImVec2(-1.0f, 68.0f));
    ImGui::Spacing();
    const std::string bytes = FormatBytes(state.cacheTotalBytes);
    DrawCard("cache-size", T("CACHE SIZE", "UKURAN CACHE"),
             bytes.c_str(), T("Total processed file size", "Total ukuran file hasil proses"),
             false, ImVec2(-1.0f, 68.0f));

    ImGui::Spacing();
    ImGui::TextDisabled(T("%zu DETECTED IFP PROFILES", "%zu PROFIL IFP TERDETEKSI"),
                        state.detectedIfpFiles.size());
    ImGui::Spacing();

    {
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
}

static void DrawSettings(SkinAnimMenuState& state,
                         const SkinAnimMenuCallbacks& callbacks) {
    DrawPageHeading(T("Preferences", "Pengaturan"),
                    T("Configure the menu and file handling", "Atur tampilan menu dan pengelolaan file"));

    ImGui::TextDisabled("%s", T("INTERFACE LANGUAGE", "BAHASA ANTARMUKA"));
    if (DrawCard("lang-en", "ENGLISH", T("Interface language", "Bahasa antarmuka"),
                 g_language == 0 ? T("SELECTED", "DIPILIH") : "",
                 g_language == 0, ImVec2(-1.0f, 68.0f))) {
        g_language = 0;
        if (callbacks.onLanguageChanged) callbacks.onLanguageChanged(g_language);
    }
    ImGui::Spacing();
    if (DrawCard("lang-id", "INDONESIA", T("Bahasa Indonesia", "Bahasa Indonesia"),
                 g_language == 1 ? T("SELECTED", "DIPILIH") : "",
                 g_language == 1, ImVec2(-1.0f, 68.0f))) {
        g_language = 1;
        if (callbacks.onLanguageChanged) callbacks.onLanguageChanged(g_language);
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
    s.WindowRounding = 13.0f; s.ChildRounding = 8.0f; s.FrameRounding = 7.0f;
    s.PopupRounding = 8.0f; s.ScrollbarRounding = 5.0f; s.GrabRounding = 5.0f;
    s.WindowBorderSize = 1.0f; s.ChildBorderSize = 1.0f; s.FrameBorderSize = 0.0f;
    s.WindowPadding = ImVec2(12.0f, 11.0f);
    s.FramePadding = ImVec2(10.0f, 9.0f);
    s.ItemSpacing = ImVec2(8.0f, 9.0f);
    s.ItemInnerSpacing = ImVec2(7.0f, 6.0f);
    s.ScrollbarSize = 9.0f;
    ImVec4* c = s.Colors;
    c[ImGuiCol_Text] = ImVec4(.94f,.93f,.97f,1);
    c[ImGuiCol_TextDisabled] = ImVec4(.48f,.47f,.53f,1);
    c[ImGuiCol_WindowBg] = ImVec4(.025f,.025f,.03f,.99f);
    c[ImGuiCol_ChildBg] = ImVec4(.045f,.045f,.052f,1);
    c[ImGuiCol_PopupBg] = ImVec4(.035f,.035f,.045f,.99f);
    c[ImGuiCol_Border] = ImVec4(.18f,.18f,.21f,.8f);
    c[ImGuiCol_BorderShadow] = ImVec4(0,0,0,0);
    c[ImGuiCol_FrameBg] = ImVec4(.09f,.09f,.105f,1);
    c[ImGuiCol_FrameBgHovered] = ImVec4(.14f,.12f,.17f,1);
    c[ImGuiCol_FrameBgActive] = ImVec4(.19f,.15f,.24f,1);
    c[ImGuiCol_CheckMark] = ImVec4(.68f,.43f,.98f,1);
    c[ImGuiCol_SliderGrab] = ImVec4(.62f,.39f,.94f,1);
    c[ImGuiCol_SliderGrabActive] = ImVec4(.76f,.58f,1,1);
    c[ImGuiCol_Button] = ImVec4(.12f,.095f,.16f,1);
    c[ImGuiCol_ButtonHovered] = ImVec4(.24f,.16f,.33f,1);
    c[ImGuiCol_ButtonActive] = ImVec4(.36f,.22f,.49f,1);
    c[ImGuiCol_Header] = ImVec4(.22f,.15f,.30f,1);
    c[ImGuiCol_HeaderHovered] = ImVec4(.34f,.22f,.46f,1);
    c[ImGuiCol_HeaderActive] = ImVec4(.43f,.27f,.59f,1);
    c[ImGuiCol_Tab] = ImVec4(.07f,.07f,.085f,1);
    c[ImGuiCol_TabHovered] = ImVec4(.32f,.21f,.44f,1);
    c[ImGuiCol_TabSelected] = ImVec4(.28f,.18f,.39f,1);
    c[ImGuiCol_TabDimmed] = ImVec4(.05f,.05f,.06f,1);
    c[ImGuiCol_TabDimmedSelected] = ImVec4(.17f,.12f,.23f,1);
    c[ImGuiCol_Separator] = ImVec4(.18f,.18f,.20f,1);
    c[ImGuiCol_SeparatorHovered] = ImVec4(.60f,.39f,.82f,1);
    c[ImGuiCol_SeparatorActive] = ImVec4(.72f,.49f,.96f,1);
    c[ImGuiCol_ScrollbarBg] = ImVec4(.02f,.02f,.025f,.5f);
    c[ImGuiCol_ScrollbarGrab] = ImVec4(.24f,.21f,.28f,1);
    c[ImGuiCol_ScrollbarGrabHovered] = ImVec4(.42f,.31f,.54f,1);
    c[ImGuiCol_ScrollbarGrabActive] = ImVec4(.60f,.42f,.78f,1);
}

void DrawSkinAnimMenu(SkinAnimMenuState& state, const SkinAnimMenuCallbacks& callbacks) {
    const float scale = std::clamp(state.uiScale, 0.85f, 1.20f);
    const ImVec2 display = ImGui::GetIO().DisplaySize;
    static ImVec2 previousDisplay(0.0f, 0.0f);
    static int activePage = 0;
    static int activeSubPage = 0;

    if (previousDisplay.x > 0.0f && previousDisplay.y > 0.0f &&
        (previousDisplay.x != display.x || previousDisplay.y != display.y)) {
        ImGui::GetIO().AddMouseButtonEvent(0, false);
        state.toggleBtnX = 16.0f;
        state.toggleBtnY = std::clamp(display.y * 0.55f, 16.0f,
                                      std::max(16.0f, display.y - 72.0f * scale));
    }
    previousDisplay = display;

    if (state.menuOpen) {
        // Untitled UI settings-page composition: fixed vertical navigation,
        // page header, horizontal section marker, and one scrollable content pane.
        const float width = std::clamp(display.x * 0.94f, 480.0f, 1180.0f);
        const float height = std::clamp(display.y * 0.92f, 300.0f, 900.0f);
        ImGui::SetNextWindowPos(ImVec2((display.x - width) * 0.5f,
                                       (display.y - height) * 0.5f), ImGuiCond_Always);
        ImGui::SetNextWindowSize(ImVec2(width, height), ImGuiCond_Always);

        const ImGuiWindowFlags flags = ImGuiWindowFlags_NoCollapse |
            ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoResize |
            ImGuiWindowFlags_NoTitleBar;
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
        ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.22f, 0.21f, 0.25f, 1.0f));

        if (ImGui::Begin("##DamzSkinAnimationPanel", &state.menuOpen, flags)) {
            const float sideW = std::clamp(width * 0.205f, 176.0f, 232.0f);
            const float gap = 1.0f;

            // Fixed sidebar. Text-only navigation avoids missing-glyph '?' icons.
            ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.045f, 0.045f, 0.055f, 1.0f));
            ImGui::BeginChild("##Sidebar", ImVec2(sideW, 0.0f), true,
                ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
            ImGui::SetCursorPos(ImVec2(18.0f, 20.0f));
            ImGui::TextColored(ImVec4(0.75f, 0.61f, 1.0f, 1.0f), "DAMZ");
            ImGui::SameLine();
            ImGui::TextUnformatted("SKIN ANIMATION");
            ImGui::SetCursorPosX(18.0f);
            ImGui::TextDisabled("%s", T("WORKSPACE", "RUANG KERJA"));
            ImGui::SetCursorPosY(ImGui::GetCursorPosY() + 18.0f);
            ImGui::SetCursorPosX(18.0f);
            ImGui::TextDisabled("%s", T("MENU", "MENU"));
            ImGui::Spacing();

            const char* nav[4] = {
                T("Skin profiles", "Profil skin"),
                T("Animations", "Animasi"),
                T("File cache", "Cache file"),
                T("Settings", "Pengaturan")
            };
            for (int i = 0; i < 4; ++i) {
                ImGui::PushID(100 + i);
                const bool selected = activePage == i;
                ImGui::PushStyleColor(ImGuiCol_Button,
                    selected ? ImVec4(0.22f, 0.15f, 0.32f, 1.0f)
                             : ImVec4(0.045f, 0.045f, 0.055f, 0.0f));
                ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.14f, 0.12f, 0.17f, 1.0f));
                ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.28f, 0.19f, 0.40f, 1.0f));
                ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 7.0f);
                ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(12.0f, 13.0f));
                if (ImGui::Button(nav[i], ImVec2(-1.0f, 48.0f))) {
                    activePage = i;
                    activeSubPage = 0;
                }
                ImGui::PopStyleVar(2);
                ImGui::PopStyleColor(3);
                ImGui::PopID();
                ImGui::Spacing();
            }

            ImGui::SetCursorPosY(std::max(ImGui::GetCursorPosY(), ImGui::GetWindowHeight() - 62.0f));
            ImGui::SetCursorPosX(18.0f);
            ImGui::Separator();
            ImGui::SetCursorPosX(18.0f);
            ImGui::TextDisabled("v1.0  •  %s", T("ARM64", "ARM64"));
            ImGui::EndChild();
            ImGui::PopStyleColor();

            ImGui::SameLine(0.0f, gap);
            ImGui::BeginChild("##MainArea", ImVec2(0.0f, 0.0f), false,
                ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);

            const char* pageTitle[4] = {
                T("Skin profiles", "Profil skin"),
                T("Animation controls", "Kontrol animasi"),
                T("File cache", "Cache file"),
                T("Settings", "Pengaturan")
            };
            const char* pageDescription[4] = {
                T("Manage skin-specific animation profiles.", "Kelola profil animasi untuk setiap skin."),
                T("Choose which animation redirects are active.", "Atur jenis animasi yang diaktifkan."),
                T("Review files detected by the plugin.", "Periksa file yang terdeteksi plugin."),
                T("Manage your interface and file preferences.", "Atur tampilan dan preferensi file.")
            };

            // Fixed page header with clear title and explicit actions.
            ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.035f, 0.035f, 0.043f, 1.0f));
            ImGui::BeginChild("##PageHeader", ImVec2(0.0f, 92.0f), false,
                ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
            ImGui::SetCursorPos(ImVec2(24.0f, 15.0f));
            ImGui::Text("%s", pageTitle[activePage]);
            ImGui::SameLine();
            ImGui::SetCursorPosX(std::max(ImGui::GetCursorPosX(), ImGui::GetWindowWidth() - 124.0f));
            if (ImGui::Button(T("Save changes", "Simpan"), ImVec2(92.0f, 34.0f))) {
                if (callbacks.onSaveConfig) callbacks.onSaveConfig();
            }
            ImGui::SameLine();
            if (ImGui::Button("X", ImVec2(34.0f, 34.0f))) state.menuOpen = false;
            ImGui::SetCursorPos(ImVec2(24.0f, 49.0f));
            ImGui::TextDisabled("%s", pageDescription[activePage]);
            ImGui::EndChild();
            ImGui::PopStyleColor();

            // Horizontal tabs follow the settings-page pattern. These are
            // contextual section labels, not a second copy of sidebar navigation.
            const char* sectionTitle[4] = {
                T("Profiles", "Profil"),
                T("Controls", "Kontrol"),
                T("Overview", "Ringkasan"),
                T("Preferences", "Preferensi")
            };
            const char* sectionHint[4] = {
                T("PROFILE MANAGEMENT", "PENGELOLAAN PROFIL"),
                T("ANIMATION MODULES", "MODUL ANIMASI"),
                T("FILE INFORMATION", "INFORMASI FILE"),
                T("GENERAL OPTIONS", "PENGATURAN UMUM")
            };
            ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.035f, 0.035f, 0.043f, 1.0f));
            ImGui::BeginChild("##SectionTabs", ImVec2(0.0f, 62.0f), false,
                ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
            ImGui::SetCursorPos(ImVec2(24.0f, 13.0f));
            ImGui::TextUnformatted(sectionTitle[activePage]);
            const ImVec2 tabMin = ImGui::GetItemRectMin();
            const ImVec2 tabMax = ImGui::GetItemRectMax();
            ImGui::GetWindowDrawList()->AddLine(
                ImVec2(tabMin.x, tabMax.y + 11.0f),
                ImVec2(tabMax.x + 18.0f, tabMax.y + 11.0f),
                ImGui::GetColorU32(ImVec4(0.72f, 0.55f, 0.98f, 1.0f)), 2.5f);
            ImGui::SetCursorPos(ImVec2(std::max(tabMax.x + 42.0f, 210.0f), 17.0f));
            ImGui::TextDisabled("%s", sectionHint[activePage]);
            ImGui::SetCursorPos(ImVec2(24.0f, 50.0f));
            ImGui::Separator();
            ImGui::EndChild();
            ImGui::PopStyleColor();

            // The only scrollable surface in the window.
            ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.055f, 0.055f, 0.065f, 1.0f));
            ImGui::BeginChild("##ScrollablePageContent", ImVec2(0.0f, 0.0f), true,
                ImGuiWindowFlags_AlwaysVerticalScrollbar);
            ImGui::SetCursorPosX(24.0f);
            ImGui::SetCursorPosY(20.0f);
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(18.0f, 16.0f));
            if (activePage == 0) DrawSkinManager(state, callbacks);
            else if (activePage == 1) DrawModules(state, callbacks);
            else if (activePage == 2) DrawCache(state);
            else DrawSettings(state, callbacks);
            ImGui::PopStyleVar();
            ImGui::EndChild();
            ImGui::PopStyleColor();

            ImGui::EndChild();
        }
        ImGui::End();
        ImGui::PopStyleColor();
        ImGui::PopStyleVar();
    }

    DrawFloatingButton(state, scale);
}

} // namespace damz::ui
