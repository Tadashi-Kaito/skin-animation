#include "SkinAnimMenu.h"
#include "SkinCatalog.h"

#include "imgui.h"
#include "imgui_internal.h"
#include "silta/silta.hpp"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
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

static bool EqualsIgnoreCase(const std::string& left, const std::string& right) {
    if (left.size() != right.size()) return false;
    for (size_t i = 0; i < left.size(); ++i) {
        if (std::tolower(static_cast<unsigned char>(left[i])) !=
            std::tolower(static_cast<unsigned char>(right[i]))) return false;
    }
    return true;
}

static bool PathHasDirectoryNamed(const std::string& path, const std::string& model) {
    const size_t fileStart = path.find_last_of("/\\");
    if (fileStart == std::string::npos) return false;
    size_t start = 0;
    while (start < fileStart) {
        while (start < fileStart && (path[start] == '/' || path[start] == '\\')) ++start;
        size_t end = start;
        while (end < fileStart && path[end] != '/' && path[end] != '\\') ++end;
        if (end > start && EqualsIgnoreCase(path.substr(start, end - start), model))
            return true;
        start = end + 1;
    }
    return false;
}

static bool HasIfpForModel(const std::vector<std::string>& files, const std::string& model) {
    for (const std::string& file : files) {
        if (EqualsIgnoreCase(SkinStem(file), model) ||
            PathHasDirectoryNamed(file, model)) return true;
    }
    return false;
}

static bool IsInsideStandardSkinPackage(
    const std::string& path, const std::vector<SkinCatalogEntry>& catalog) {
    const size_t fileStart = path.find_last_of("/\\");
    if (fileStart == std::string::npos) return false;
    size_t start = 0;
    while (start < fileStart) {
        while (start < fileStart && (path[start] == '/' || path[start] == '\\')) ++start;
        size_t end = start;
        while (end < fileStart && path[end] != '/' && path[end] != '\\') ++end;
        if (end > start) {
            const std::string component = path.substr(start, end - start);
            for (const auto& skin : catalog) {
                if (EqualsIgnoreCase(component, skin.model)) return true;
            }
        }
        start = end + 1;
    }
    return false;
}

static bool DrawSkinCatalogCard(const char* id, const char* title, const char* subtitle,
                                bool available, bool selected) {
    bool pressed = false;
    if (auto card = silta::Card({.width = silta::fill, .id = id})) {
        {
            auto header = silta::CardHeader();
            silta::CardTitle(title ? title : "");
            if (subtitle && subtitle[0]) silta::CardDescription(subtitle);
        }
        {
            auto content = silta::CardContent({.gap = 10.0f});
            silta::Badge(available ? T("IFP AVAILABLE", "IFP TERSEDIA")
                                   : T("IFP NOT DETECTED", "IFP TIDAK TERDETEKSI"), {
                .variant = available ? silta::Variant::primary : silta::Variant::secondary
            });
            pressed = silta::Button(selected ? T("Selected", "Dipilih") : T("Select skin", "Pilih skin"), {
                .variant = selected ? silta::Variant::secondary : silta::Variant::outline,
                .size = silta::Size::lg,
                .width = silta::fill
            });
        }
    }
    return pressed;
}

// Silta-based touch-friendly card. The action remains a large explicit button
// so the tappable target is easy to hit on a phone screen.
static bool DrawCard(const char* id, const char* title, const char* subtitle,
                     const char* status, bool active, ImVec2 size) {
    (void)size;
    bool pressed = false;
    if (auto card = silta::Card({.width = silta::fill, .id = id})) {
        {
            auto header = silta::CardHeader();
            silta::CardTitle(title ? title : "");
            if (subtitle && subtitle[0]) silta::CardDescription(subtitle);
        }
        {
            auto content = silta::CardContent({.gap = 10.0f});
            if (status && status[0]) {
                silta::Badge(status, {.variant = active ? silta::Variant::primary
                                                        : silta::Variant::secondary});
            }
            pressed = silta::Button(T("Select", "Pilih"), {
                .variant = active ? silta::Variant::secondary : silta::Variant::outline,
                .size = silta::Size::lg,
                .width = silta::fill
            });
        }
    }
    return pressed;
}

static void DrawInfoCard(const char* id, const char* title, const char* detail,
                          const char* status, bool active) {
    if (auto card = silta::Card({.width = silta::fill, .id = id})) {
        {
            auto header = silta::CardHeader();
            silta::CardTitle(title ? title : "");
            if (detail && detail[0]) silta::CardDescription(detail);
        }
        if (status && status[0]) {
            auto content = silta::CardContent();
            silta::Badge(status, {.variant = active ? silta::Variant::primary
                                                     : silta::Variant::secondary});
        }
    }
}

static void DrawPageHeading(const char* title, const char* detail) {
    if (auto card = silta::Card({.width = silta::fill, .id = "page-heading"})) {
        auto header = silta::CardHeader();
        silta::CardTitle(title ? title : "");
        if (detail && detail[0]) silta::CardDescription(detail);
    }
}

static void DrawSkinManager(SkinAnimMenuState& state,
                            const SkinAnimMenuCallbacks& callbacks) {
    static char search[96] = {};
    static std::string previousSearch;
    static int visibleLimit = 8;
    static bool filterInitialized = false;
    static std::vector<size_t> matchingSkinIndices;

    DrawPageHeading(T("Choose your player skin", "Pilih skin karakter"),
                    T("Search by ID or model name, then tap a skin to apply it to the player.",
                      "Cari berdasarkan ID atau nama model, lalu ketuk skin untuk menerapkannya ke karakter."));

    static bool showSearchKeyboard = false;
    silta::Input("##SkinSearch", search, sizeof(search), {
        .placeholder = T("Type ID or model name (e.g. 91 / WFYRI)...",
                         "Ketik ID atau nama model (contoh: 91 / WFYRI)..."),
        .width = silta::fill
    });
    if (ImGui::IsItemActivated()) showSearchKeyboard = true;

    if (silta::Button(showSearchKeyboard
            ? T("Hide keyboard", "Tutup keyboard")
            : T("Open keyboard", "Buka keyboard"), {
            .variant = silta::Variant::outline,
            .size = silta::Size::md
        })) {
        showSearchKeyboard = !showSearchKeyboard;
    }

    if (showSearchKeyboard) {
        const auto append = [&](char value) {
            const size_t length = std::strlen(search);
            if (length + 1 < sizeof(search)) {
                search[length] = value;
                search[length + 1] = '\0';
            }
        };
        const auto drawKeyRow = [&](const char* keys, int rowId) {
            const int count = static_cast<int>(std::strlen(keys));
            const float gap = 4.0f;
            const float width = std::max(22.0f,
                (ImGui::GetContentRegionAvail().x - gap * (count - 1)) / count);
            ImGui::PushID(rowId);
            for (int i = 0; i < count; ++i) {
                ImGui::PushID(i);
                char label[2] = {keys[i], '\0'};
                if (silta::Button(label, {
                    .variant = silta::Variant::secondary,
                    .size = silta::Size::md,
                    .width = width
                })) append(keys[i]);
                ImGui::PopID();
                if (i + 1 < count) ImGui::SameLine(0.0f, gap);
            }
            ImGui::PopID();
            ImGui::Spacing();
        };
        drawKeyRow("1234567890", 0);
        drawKeyRow("QWERTYUIOP", 1);
        drawKeyRow("ASDFGHJKL", 2);
        drawKeyRow("ZXCVBNM", 3);

        const float actionGap = 5.0f;
        const float actionWidth = (ImGui::GetContentRegionAvail().x - actionGap * 2.0f) / 3.0f;
        if (silta::Button(T("SPACE", "SPASI"), {
            .variant = silta::Variant::outline, .size = silta::Size::md, .width = actionWidth
        })) append(' ');
        ImGui::SameLine(0.0f, actionGap);
        if (silta::Button(T("BACKSPACE", "HAPUS"), {
            .variant = silta::Variant::outline, .size = silta::Size::md, .width = actionWidth
        })) {
            const size_t length = std::strlen(search);
            if (length > 0) search[length - 1] = '\0';
        }
        ImGui::SameLine(0.0f, actionGap);
        if (silta::Button(T("CLEAR", "BERSIHKAN"), {
            .variant = silta::Variant::outline, .size = silta::Size::md, .width = actionWidth
        })) search[0] = '\0';
    }

    const auto& catalog = GetSkinCatalog();
    if (!filterInitialized || previousSearch != search) {
        previousSearch = search;
        visibleLimit = 8;
        matchingSkinIndices.clear();
        matchingSkinIndices.reserve(catalog.size());
        for (size_t i = 0; i < catalog.size(); ++i) {
            const std::string idText = std::to_string(catalog[i].id);
            if (ContainsIgnoreCase(catalog[i].model, search) ||
                ContainsIgnoreCase(idText, search)) {
                matchingSkinIndices.push_back(i);
            }
        }
        filterInitialized = true;
    }
    ImGui::Spacing();

    // Build the IFP availability map only when the detected-file inventory
    // changes. Previously every UI frame rescanned every file for all 311 skins.
    static std::vector<std::string> availabilityFiles;
    static std::vector<bool> availabilityBySkin;
    static std::vector<std::string> customProfileFiles;
    static int availableCountCache = -1;
    if (availabilityFiles != state.detectedIfpFiles ||
        availabilityBySkin.size() != catalog.size()) {
        availabilityFiles = state.detectedIfpFiles;
        availabilityBySkin.assign(catalog.size(), false);
        availableCountCache = 0;
        for (size_t i = 0; i < catalog.size(); ++i) {
            availabilityBySkin[i] = HasIfpForModel(availabilityFiles, catalog[i].model);
            if (availabilityBySkin[i]) ++availableCountCache;
        }

        // Custom IFPs need not be compared against all 311 catalogue entries
        // on every frame. Rebuild this small list only when the file inventory changes.
        customProfileFiles.clear();
        for (const std::string& file : availabilityFiles) {
            const std::string stem = SkinStem(file);
            const bool standardModel = std::any_of(catalog.begin(), catalog.end(),
                [&](const SkinCatalogEntry& skin) {
                    return EqualsIgnoreCase(skin.model, stem);
                });
            if (!standardModel && !IsInsideStandardSkinPackage(file, catalog))
                customProfileFiles.push_back(file);
        }
    }
    const int availableCount = availableCountCache;

    const bool hasSearch = search[0] != '\0';

    const SkinCatalogEntry* selectedEntry = nullptr;
    for (const auto& skin : catalog) {
        if (EqualsIgnoreCase(skin.model, state.selectedSkin)) {
            selectedEntry = &skin;
            break;
        }
    }
    const bool selectedFound = !state.selectedSkin.empty() &&
        HasIfpForModel(state.detectedIfpFiles, state.selectedSkin);
    std::string selectedTitle = state.selectedSkin.empty()
        ? T("No skin selected", "Belum ada skin dipilih")
        : state.selectedSkin;
    if (selectedEntry) selectedTitle = "#" + std::to_string(selectedEntry->id) + " · " + selectedEntry->model;

    char selectedDetail[128];
    if (selectedEntry) {
        std::snprintf(selectedDetail, sizeof(selectedDetail),
                      T("Skin model ID %d · profile selection is saved",
                        "ID model skin %d · pilihan profil disimpan"), selectedEntry->id);
    } else {
        std::snprintf(selectedDetail, sizeof(selectedDetail), "%s",
                      T("Selected animation profile", "Profil animasi yang dipilih"));
    }
    if (!hasSearch) {
        DrawInfoCard("selected-profile", selectedTitle.c_str(), selectedDetail,
                     selectedFound ? T("IFP AVAILABLE", "IFP TERSEDIA")
                                   : (state.selectedSkin.empty()
                                        ? T("NO SELECTION", "BELUM DIPILIH")
                                        : (selectedEntry ? T("IFP NOT DETECTED", "IFP TIDAK TERDETEKSI")
                                                         : T("CUSTOM IFP NOT DETECTED", "IFP KUSTOM TIDAK TERDETEKSI"))),
                     selectedFound);
        ImGui::Spacing();
    }
    if (!hasSearch) {
        char countLabel[96];
        std::snprintf(countLabel, sizeof(countLabel),
                      T("%d / %zu SKINS HAVE MATCHING IFP FILES",
                        "%d / %zu SKIN MEMILIKI FILE IFP YANG COCOK"),
                      availableCount, catalog.size());
        silta::Badge(countLabel, {.variant = silta::Variant::secondary});
        ImGui::Spacing();
    }

    char playerSkinTitle[96];
    if (selectedEntry) {
        std::snprintf(playerSkinTitle, sizeof(playerSkinTitle), "#%d · %s",
                      selectedEntry->id, selectedEntry->model.c_str());
    } else if (state.playerModelId >= 0) {
        std::snprintf(playerSkinTitle, sizeof(playerSkinTitle), "#%d · %s",
                      state.playerModelId,
                      state.playerModelName.empty() ? "selected" : state.playerModelName.c_str());
    } else {
        std::snprintf(playerSkinTitle, sizeof(playerSkinTitle), "%s",
                      T("No player skin selected", "Belum memilih skin karakter"));
    }
    const bool playerSkinApplied = state.playerModelId >= 0 &&
        state.activeModelIndex == state.playerModelId;
    if (!hasSearch) {
        DrawInfoCard("player-model-selection",
            T("Player character skin", "Skin karakter pemain"),
            playerSkinTitle,
            playerSkinApplied ? T("CURRENTLY APPLIED", "SEDANG DIGUNAKAN")
                              : (state.playerModelId >= 0
                                    ? T("APPLYING / WAITING", "MENUNGGU DITERAPKAN")
                                    : T("TAP A SKIN BELOW", "KETUK SKIN DI BAWAH")),
            playerSkinApplied);
        ImGui::Spacing();
    }

    if (!hasSearch && state.detectedIfpFiles.empty()) {
        DrawInfoCard("empty-profiles",
            T("No IFP profiles detected", "Belum ada profil IFP"),
            T("Place loose .ifp files in Animations or group them under Animations/<SKIN>/. All catalogue skins remain searchable.",
              "Letakkan file .ifp langsung di Animations atau kelompokkan di Animations/<SKIN>/. Semua skin di katalog tetap bisa dicari."),
            T("WAITING FOR FILES", "MENUNGGU FILE"), false);
        ImGui::Spacing();
    }

    const int matchCount = static_cast<int>(matchingSkinIndices.size());
    int shown = 0;
    for (size_t matchPos = 0;
         matchPos < matchingSkinIndices.size() && shown < visibleLimit;
         ++matchPos) {
        const size_t skinIndex = matchingSkinIndices[matchPos];
        const auto& skin = catalog[skinIndex];

        char title[96];
        std::snprintf(title, sizeof(title), "#%d  ·  %s", skin.id, skin.model.c_str());
        char subtitle[96];
        std::snprintf(subtitle, sizeof(subtitle), "%s",
                      T("GTA San Andreas skin model", "Model skin GTA San Andreas"));
        const bool available = availabilityBySkin[skinIndex];
        const bool selected = state.playerModelId == skin.id;
        const std::string cardId = "skin-catalog-" + std::to_string(skin.id);
        if (DrawSkinCatalogCard(cardId.c_str(), title, subtitle, available, selected)) {
            state.selectedSkin = skin.model;
            state.playerModelId = skin.id;
            state.playerModelName = skin.model;
            if (callbacks.onSkinSelected) callbacks.onSkinSelected(skin.model);
            if (callbacks.onPlayerModelSelected)
                callbacks.onPlayerModelSelected(skin.id, skin.model);
        }
        ImGui::Spacing();
        ++shown;
    }

    if (matchCount == 0) {
        DrawInfoCard("no-search-match",
            T("No matching skin", "Skin tidak ditemukan"),
            T("Try a different skin ID or model name.", "Coba ID skin atau nama model lain."),
            T("NO RESULTS", "TIDAK ADA HASIL"), false);
    } else {
        char resultLabel[80];
        std::snprintf(resultLabel, sizeof(resultLabel),
                      T("SHOWING %d OF %d MATCHES", "MENAMPILKAN %d DARI %d HASIL"),
                      shown, matchCount);
        silta::Badge(resultLabel, {.variant = silta::Variant::secondary});
        if (matchCount > shown) {
            ImGui::Spacing();
            if (silta::Button(T("Show 8 more skins", "Tampilkan 8 skin lagi"), {
                .variant = silta::Variant::outline,
                .size = silta::Size::lg,
                .width = silta::fill
            })) visibleLimit += 8;
        }
    }

    int customCount = 0;
    int customShown = 0;
    for (const std::string& file : customProfileFiles) {
        const std::string stem = SkinStem(file);
        if (!ContainsIgnoreCase(stem, search) && !ContainsIgnoreCase(file, search)) continue;
        ++customCount;
        if (customShown >= 4) continue;

        ImGui::Spacing();
        const std::string cardId = "custom-ifp-" + std::to_string(customShown) + "-" + stem;
        if (DrawCard(cardId.c_str(), stem.c_str(),
                     T("Custom IFP profile · no standard skin ID mapping",
                       "Profil IFP kustom · tidak memiliki ID skin standar"),
                     T("IFP READY", "IFP TERSEDIA"),
                     EqualsIgnoreCase(state.selectedSkin, stem), ImVec2(-1.0f, 72.0f))) {
            state.selectedSkin = stem;
            if (callbacks.onSkinSelected) callbacks.onSkinSelected(stem);
        }
        ++customShown;
    }
    if (customCount > 0) {
        ImGui::Spacing();
        char customLabel[80];
        std::snprintf(customLabel, sizeof(customLabel),
                      T("%d CUSTOM IFP PROFILES", "%d PROFIL IFP KUSTOM"), customCount);
        silta::Badge(customLabel, {.variant = silta::Variant::secondary});
        if (customCount > customShown) {
            ImGui::Spacing();
            DrawInfoCard("custom-ifp-more",
                T("More custom profiles detected", "Masih ada profil kustom lainnya"),
                T("Use a more specific filename search to narrow the list.",
                  "Gunakan pencarian nama file yang lebih spesifik untuk menyaring daftar."),
                T("LIST LIMITED", "DAFTAR DIBATASI"), false);
        }
    }
}

static void DrawToggleCard(const char* id, const char* title, const char* detail,
                           bool& value, float width,
                           const SkinAnimMenuCallbacks& callbacks) {
    (void)width;
    bool changed = false;
    if (auto card = silta::Card({.width = silta::fill, .id = id})) {
        {
            auto header = silta::CardHeader();
            silta::CardTitle(title);
            if (detail && detail[0]) silta::CardDescription(detail);
        }
        {
            auto content = silta::CardContent();
            changed = silta::Switch(T("Enable", "Aktifkan"), &value);
        }
    }
    if (changed) NotifySettingsChanged(callbacks);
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
    silta::Badge(T("ANIMATION TYPES", "JENIS ANIMASI"),
                 {.variant = silta::Variant::secondary});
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
    silta::Badge(T("LIVE PLAYER STATUS", "STATUS KARAKTER"),
                 {.variant = silta::Variant::secondary});
    char liveDetail[192];
    std::snprintf(liveDetail, sizeof(liveDetail), "%s: %d  •  %s: %s",
                  T("Model ID", "ID Model"), state.activeModelIndex,
                  T("IFP block", "Blok IFP"),
                  state.activePrivateBlock.empty() ? "vanilla" : state.activePrivateBlock.c_str());
    char mappedStatus[64];
    std::snprintf(mappedStatus, sizeof(mappedStatus), T("%u MAPPED ANIMATIONS", "%u ANIMASI TERPETAKAN"),
                  state.activeMappedAnims);
    DrawInfoCard("live-player-info",
                 state.activeModelName.empty() ? "—" : state.activeModelName.c_str(),
                 liveDetail, mappedStatus, state.activeMappedAnims > 0);

    if (!state.lastStatusMessage.empty()) {
        ImGui::Spacing();
        DrawInfoCard("animation-status", T("Latest status", "Status terakhir"),
                     state.lastStatusMessage.c_str(), T("PLUGIN STATUS", "STATUS PLUGIN"), true);
    }
}

static void DrawCache(SkinAnimMenuState& state) {
    DrawPageHeading(T("Animation files", "File animasi"),
                    T("Overview of files detected by the plugin", "Ringkasan file yang terdeteksi plugin"));

    const std::string count = std::to_string(state.cacheFileCount);
    DrawInfoCard("cache-count", T("PREPARED FILES", "FILE PREPARED"),
                 count.c_str(), T("Processed animation files", "File animasi hasil proses"),
                 state.cacheFileCount > 0);
    ImGui::Spacing();
    const std::string bytes = FormatBytes(state.cacheTotalBytes);
    DrawInfoCard("cache-size", T("CACHE SIZE", "UKURAN CACHE"),
                 bytes.c_str(), T("Total processed file size", "Total ukuran file hasil proses"),
                 state.cacheTotalBytes > 0);

    ImGui::Spacing();
    char detectedCount[64];
    std::snprintf(detectedCount, sizeof(detectedCount),
                  T("%zu DETECTED IFP PROFILES", "%zu PROFIL IFP TERDETEKSI"),
                  state.detectedIfpFiles.size());
    silta::Badge(detectedCount, {.variant = silta::Variant::secondary});
    ImGui::Spacing();

    {
        if (state.detectedIfpFiles.empty()) {
            DrawInfoCard("empty-cache", T("No IFP files found", "Tidak ada file IFP"),
                         T("Detected original animation files will appear here.",
                           "File animasi asli yang terdeteksi akan muncul di sini."),
                         T("EMPTY", "KOSONG"), false);
        } else {
            for (size_t i = 0; i < state.detectedIfpFiles.size(); ++i) {
                const std::string stem = SkinStem(state.detectedIfpFiles[i]);
                const std::string rowId = "ifp-file-" + std::to_string(i);
                DrawInfoCard(rowId.c_str(), stem.c_str(), state.detectedIfpFiles[i].c_str(),
                             T("DETECTED", "TERDETEKSI"), true);
                ImGui::Spacing();
            }
        }
    }
}

static void DrawSettings(SkinAnimMenuState& state,
                         const SkinAnimMenuCallbacks& callbacks) {
    DrawPageHeading(T("Preferences", "Pengaturan"),
                    T("Configure the menu and file handling", "Atur tampilan menu dan pengelolaan file"));

    silta::Badge(T("INTERFACE LANGUAGE", "BAHASA ANTARMUKA"),
                 {.variant = silta::Variant::secondary});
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
    silta::Badge(T("FILE MANAGEMENT", "PENGELOLAAN FILE"),
                 {.variant = silta::Variant::secondary});
    DrawToggleCard("autodelete",
        T("CLEAN PREPARED AFTER LOAD", "BERSIHKAN PREPARED SETELAH DIMUAT"),
        T("Remove processed files only after a successful read",
          "Hapus file hasil proses hanya setelah berhasil dibaca"),
        state.autoDeletePreparedAfterLoad,
        ImGui::GetContentRegionAvail().x, callbacks);

    ImGui::Spacing();
    DrawInfoCard("file-folder-guidance",
        T("Folder structure", "Struktur folder"),
        T("Original IFP files stay in Animations. Prepared is reserved for processed copies.",
          "File IFP asli tetap berada di Animations. Folder Prepared khusus untuk salinan hasil proses."),
        T("FILE GUIDANCE", "PANDUAN FILE"), true);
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
        ImGui::SetCursorPos(ImVec2(0.0f, 0.0f));
        const bool clicked = silta::Button("Anim", {
            .variant = silta::Variant::primary,
            .size = silta::Size::lg,
            .width = silta::fill
        });
        const bool dragging = ImGui::IsItemActive() && ImGui::IsMouseDragging(0, 5.0f);
        if (dragging) {
            const ImVec2 delta = ImGui::GetIO().MouseDelta;
            state.toggleBtnX += delta.x;
            state.toggleBtnY += delta.y;
        } else if (clicked) {
            state.menuOpen = !state.menuOpen;
        }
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
        // Keep the panel inside the actual game viewport, including compact
        // phones and split-screen layouts. Never force a minimum wider than
        // the available display area.
        const float width = std::max(0.0f, std::min(display.x - 16.0f,
            std::max(320.0f, display.x * 0.94f)));
        const float height = std::max(0.0f, std::min(display.y - 16.0f,
            std::max(240.0f, display.y * 0.92f)));
        ImGui::SetNextWindowPos(ImVec2((display.x - width) * 0.5f,
                                       (display.y - height) * 0.5f), ImGuiCond_Always);
        ImGui::SetNextWindowSize(ImVec2(width, height), ImGuiCond_Always);

        const ImGuiWindowFlags flags = ImGuiWindowFlags_NoCollapse |
            ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoResize |
            ImGuiWindowFlags_NoTitleBar;
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
        ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.22f, 0.21f, 0.25f, 1.0f));

        if (ImGui::Begin("##DamzSkinAnimationPanel", &state.menuOpen, flags)) {
            // Shrink navigation before it crowds the page on narrow screens.
            const float sideW = std::min(232.0f,
                std::max(std::min(176.0f, width * 0.34f), width * 0.205f));
            const float gap = 1.0f;

            // Fixed sidebar. Text-only navigation avoids missing-glyph '?' icons.
            ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.045f, 0.045f, 0.055f, 1.0f));
            ImGui::BeginChild("##Sidebar", ImVec2(sideW, 0.0f), true,
                ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
            ImGui::SetCursorPos(ImVec2(12.0f, 14.0f));
            if (sideW >= 150.0f) {
                if (auto brand = silta::Card({.width = silta::fill, .id = "sidebar-brand"})) {
                    auto brandHeader = silta::CardHeader();
                    silta::CardTitle("DAMZ SKIN ANIMATION");
                    silta::CardDescription(T("Workspace", "Ruang kerja"));
                }
            } else {
                silta::Badge("DAMZ", {.variant = silta::Variant::primary});
            }
            ImGui::SetCursorPosX(18.0f);
            silta::Badge(T("MENU", "MENU"), {.variant = silta::Variant::secondary});
            ImGui::Spacing();

            const bool compactNav = sideW < 150.0f;
            const char* nav[3] = {
                compactNav ? T("Skins", "Skin") : T("Skin profiles", "Profil skin"),
                compactNav ? T("Anim.", "Anim.") : T("Animations", "Animasi"),
                compactNav ? T("Config", "Atur") : T("Settings", "Pengaturan")
            };
            for (int i = 0; i < 3; ++i) {
                ImGui::PushID(100 + i);
                const bool selected = activePage == i;
                if (silta::Button(nav[i], {
                    .variant = selected ? silta::Variant::secondary : silta::Variant::outline,
                    .size = silta::Size::lg,
                    .width = silta::fill
                })) {
                    activePage = i;
                    activeSubPage = 0;
                }
                ImGui::PopID();
                ImGui::Spacing();
            }

            ImGui::SetCursorPosY(std::max(ImGui::GetCursorPosY(), ImGui::GetWindowHeight() - 54.0f));
            ImGui::SetCursorPosX(18.0f);
            silta::Badge("v1.0  •  ARM64", {.variant = silta::Variant::outline});
            ImGui::EndChild();
            ImGui::PopStyleColor();

            ImGui::SameLine(0.0f, gap);
            ImGui::BeginChild("##MainArea", ImVec2(0.0f, 0.0f), false,
                ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);

            // Compact action bar. Page title and description are rendered by
            // the Silta Card heading inside the content surface, avoiding duplicates.
            ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.035f, 0.035f, 0.043f, 1.0f));
            ImGui::BeginChild("##PageHeader", ImVec2(0.0f, 64.0f), false,
                ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
            const float headerWidth = ImGui::GetWindowWidth();
            const bool compactActions = headerWidth < 430.0f;
            ImGui::SetCursorPos(ImVec2(compactActions ? 10.0f : 24.0f, 10.0f));
            if (silta::Button(compactActions ? T("Save", "Simpan")
                                             : T("Save changes", "Simpan perubahan"), {
                .variant = silta::Variant::primary,
                .size = silta::Size::lg
            })) {
                if (callbacks.onSaveConfig) callbacks.onSaveConfig();
            }
            ImGui::SameLine();
            if (silta::Button(T("Close", "Tutup"), {
                .variant = silta::Variant::outline,
                .size = silta::Size::lg
            })) state.menuOpen = false;
            ImGui::EndChild();
            ImGui::PopStyleColor();

            // Horizontal tabs follow the settings-page pattern. These are
            // contextual section labels, not a second copy of sidebar navigation.
            const char* sectionTitle[3] = {
                T("Profiles", "Profil"),
                T("Controls", "Kontrol"),
                T("Preferences", "Preferensi")
            };
            const char* sectionHint[3] = {
                T("PROFILE MANAGEMENT", "PENGELOLAAN PROFIL"),
                T("ANIMATION MODULES", "MODUL ANIMASI"),
                T("GENERAL OPTIONS", "PENGATURAN UMUM")
            };
            ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.035f, 0.035f, 0.043f, 1.0f));
            ImGui::BeginChild("##SectionTabs", ImVec2(0.0f, 62.0f), false,
                ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
            ImGui::SetCursorPos(ImVec2(24.0f, 15.0f));
            silta::Badge(sectionTitle[activePage], {.variant = silta::Variant::primary});
            if (width > 700.0f) {
                ImGui::SetCursorPos(ImVec2(205.0f, 15.0f));
                silta::Badge(sectionHint[activePage], {.variant = silta::Variant::secondary});
            }
            ImGui::SetCursorPos(ImVec2(24.0f, 50.0f));
            ImGui::Separator();
            ImGui::EndChild();
            ImGui::PopStyleColor();

            // The only scrollable surface. Scrollbars stay hidden; a finger
            // drag anywhere on the content (including over cards) scrolls naturally.
            ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.055f, 0.055f, 0.065f, 1.0f));
            ImGui::BeginChild("##ScrollablePageContent", ImVec2(0.0f, 0.0f), true,
                ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);

            // ImGui's touch backend reports a finger as mouse button 0. Track
            // the initial press, distinguish taps from drags, and capture the
            // gesture after a small threshold. Positive finger-up movement
            // advances the content down; no visible scrollbar is required.
            static bool touchTracking = false;
            static bool touchDragging = false;
            static float touchLastY = 0.0f;
            static float touchTravelY = 0.0f;
            const bool contentHovered = ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows);
            if (ImGui::IsMouseClicked(0) && contentHovered) {
                touchTracking = true;
                touchDragging = false;
                touchLastY = ImGui::GetMousePos().y;
                touchTravelY = 0.0f;
            }
            if (touchTracking && ImGui::IsMouseDown(0)) {
                const float currentY = ImGui::GetMousePos().y;
                const float deltaY = currentY - touchLastY;
                touchLastY = currentY;
                touchTravelY += std::fabs(deltaY);
                if (!touchDragging && touchTravelY >= 7.0f) {
                    touchDragging = true;
                    ImGui::ClearActiveID();
                }
                if (touchDragging && std::fabs(deltaY) > 0.01f) {
                    ImGui::SetScrollY(std::max(0.0f, ImGui::GetScrollY() - deltaY));
                    ImGui::ClearActiveID();
                }
            }
            if (touchTracking && ImGui::IsMouseReleased(0)) {
                touchTracking = false;
                touchDragging = false;
                touchTravelY = 0.0f;
            }
            ImGui::SetCursorPosX(24.0f);
            ImGui::SetCursorPosY(20.0f);
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(18.0f, 16.0f));
            if (activePage == 0) DrawSkinManager(state, callbacks);
            else if (activePage == 1) DrawModules(state, callbacks);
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
