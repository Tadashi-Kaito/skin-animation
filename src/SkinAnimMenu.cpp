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
    // Keep text inside a predictable left column and reserve the right edge for status.
    const ImVec2 clipMin(p.x + 10.0f, p.y + 5.0f);
    const ImVec2 clipMax(q.x - 8.0f, q.y - 4.0f);
    draw->PushClipRect(clipMin, ImVec2(q.x - 94.0f, q.y - 4.0f), true);
    draw->AddText(ImVec2(p.x + 14.0f, p.y + 11.0f), titleColor,
                  title ? title : "");
    if (subtitle && subtitle[0]) {
        draw->PopClipRect();
        draw->PushClipRect(clipMin, clipMax, true);
        draw->AddText(ImVec2(p.x + 14.0f, p.y + 36.0f), subColor, subtitle);
    }
    draw->PopClipRect();
    if (status && status[0]) {
        const ImVec2 statusSize = ImGui::CalcTextSize(status);
        draw->PushClipRect(ImVec2(q.x - statusSize.x - 14.0f, p.y + 5.0f),
                           ImVec2(q.x - 6.0f, p.y + 30.0f), true);
        draw->AddText(ImVec2(q.x - statusSize.x - 12.0f, p.y + 12.0f),
                      accentColor, status);
        draw->PopClipRect();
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
    if (previousDisplay.x > 0.0f && previousDisplay.y > 0.0f &&
        (previousDisplay.x != display.x || previousDisplay.y != display.y)) {
        ImGui::GetIO().AddMouseButtonEvent(0, false);
        state.toggleBtnX = 16.0f;
        state.toggleBtnY = std::clamp(display.y * 0.55f, 16.0f,
                                      std::max(16.0f, display.y - 72.0f * scale));
    }
    previousDisplay = display;

    if (state.menuOpen) {
        const float width = std::max(300.0f, std::min(display.x * 0.94f, 760.0f * scale));
        const float height = std::max(260.0f, std::min(display.y * 0.90f, 720.0f * scale));
        ImGui::SetNextWindowPos(ImVec2((display.x-width)*0.5f,(display.y-height)*0.5f),ImGuiCond_Always);
        ImGui::SetNextWindowSize(ImVec2(width,height),ImGuiCond_Always);
        const ImGuiWindowFlags flags = ImGuiWindowFlags_NoCollapse|ImGuiWindowFlags_NoSavedSettings|
            ImGuiWindowFlags_NoResize|ImGuiWindowFlags_NoTitleBar;
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,ImVec2(0,0));
        ImGui::PushStyleColor(ImGuiCol_Border,ImVec4(.20f,.19f,.23f,1));
        if (ImGui::Begin("##DamzSkinAnimationPanel",&state.menuOpen,flags)) {
            const float sideW = std::clamp(width*0.235f,94.0f,158.0f);
            const float gap=1.0f;
            // Fixed left navigation rail; only the right-hand page body scrolls.
            ImGui::BeginChild("##Sidebar",ImVec2(sideW,0),true,
                ImGuiWindowFlags_NoScrollbar|ImGuiWindowFlags_NoScrollWithMouse);
            ImGui::Dummy(ImVec2(0,3));
            ImGui::TextColored(ImVec4(.70f,.48f,.98f,1), "●");
            ImGui::SameLine();
            ImGui::TextUnformatted("ANIM");
            ImGui::Separator();
            ImGui::Spacing();
            static int activePage=0;
            const char* nav[4]={T("Skins","Skin"),T("Animations","Animasi"),T("File cache","Cache"),T("Settings","Pengaturan")};
            const char* icons[4]={"◉","▶","▤","⚙"};
            for(int i=0;i<4;++i) {
                ImGui::PushID(i);
                const bool selected=activePage==i;
                ImGui::PushStyleColor(ImGuiCol_Button, selected?ImVec4(.34f,.21f,.48f,1):ImVec4(.07f,.07f,.08f,0));
                ImGui::PushStyleColor(ImGuiCol_ButtonHovered,ImVec4(.22f,.16f,.29f,1));
                ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding,6);
                if(ImGui::Button(icons[i],ImVec2(30,34))) activePage=i;
                ImGui::SameLine();
                if(ImGui::Button(nav[i],ImVec2(-1,34))) activePage=i;
                ImGui::PopStyleVar(); ImGui::PopStyleColor(2); ImGui::PopID();
                ImGui::Spacing();
            }
            ImGui::EndChild();
            ImGui::SameLine(0,gap);
            ImGui::BeginChild("##MainArea",ImVec2(0,0),false);
            // Header stays fixed while the content pane below is the only scroll surface.
            ImGui::BeginChild("##PageHeader",ImVec2(0,66),false,
                ImGuiWindowFlags_NoScrollbar|ImGuiWindowFlags_NoScrollWithMouse);
            const char* pageTitle[4]={T("Skin profiles","Profil skin"),T("Animations","Animasi"),T("File cache","File cache"),T("Settings","Pengaturan")};
            ImGui::SetCursorPos(ImVec2(15,9));
            ImGui::Text("%s",pageTitle[activePage]);
            ImGui::SameLine();
            ImGui::SetCursorPosX(std::max(ImGui::GetCursorPosX(),ImGui::GetWindowWidth()-92));
            if(ImGui::Button(T("Save","Simpan"),ImVec2(64,30))) if(callbacks.onSaveConfig) callbacks.onSaveConfig();
            ImGui::SameLine();
            if(ImGui::Button("X",ImVec2(27,30))) state.menuOpen=false;
            ImGui::SetCursorPos(ImVec2(15,38));
            ImGui::TextDisabled("%s",T("Damz Skin Animation control panel","Panel kontrol Damz Skin Animation"));
            ImGui::EndChild();
            // A single, non-interactive section tab mirrors the reference layout.
            // Page navigation lives only in the left sidebar; this avoids duplicate controls.
            const char* sectionTabs[4]={
                T("My details","Profil skin"),
                T("Controls","Kontrol"),
                T("Inventory","Daftar file"),
                T("Preferences","Preferensi")
            };
            ImGui::SetCursorPosX(12.0f);
            const ImVec2 tabStart=ImGui::GetCursorScreenPos();
            ImGui::TextUnformatted(sectionTabs[activePage]);
            const ImVec2 tabEnd=ImGui::GetItemRectMax();
            ImGui::GetWindowDrawList()->AddLine(
                ImVec2(tabStart.x,tabEnd.y+8.0f),
                ImVec2(tabEnd.x+12.0f,tabEnd.y+8.0f),
                ImGui::GetColorU32(ImVec4(.78f,.68f,.98f,1.0f)),2.0f);
            ImGui::SetCursorPosY(ImGui::GetCursorPosY()+14.0f);
            ImGui::SetCursorPosX(10.0f);
            ImGui::Separator();
            ImGui::PushID(activePage);
            ImGui::BeginChild("##ScrollablePageContent",ImVec2(0,-1),false);
            ImGui::SetCursorPosX(12);
            ImGui::SetCursorPosY(ImGui::GetCursorPosY()+8);
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,ImVec2(10,8));
            if(activePage==0) DrawSkinManager(state,callbacks);
            else if(activePage==1) DrawModules(state,callbacks);
            else if(activePage==2) DrawCache(state);
            else DrawSettings(state,callbacks);
            ImGui::PopStyleVar();
            ImGui::EndChild();
            ImGui::PopID();
            ImGui::EndChild();
        }
        ImGui::End();
        ImGui::PopStyleColor();
        ImGui::PopStyleVar();
    }
    DrawFloatingButton(state,scale);
}

} // namespace damz::ui
