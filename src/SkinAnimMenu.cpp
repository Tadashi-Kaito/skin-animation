#include "SkinAnimMenu.h"

#include <cstdio>
#include "imgui.h"

namespace damz::ui {
namespace {

static ImVec4 RgbA(uint8_t r, uint8_t g, uint8_t b, float a = 1.0f) {
    return ImVec4(
        static_cast<float>(r) / 255.0f,
        static_cast<float>(g) / 255.0f,
        static_cast<float>(b) / 255.0f,
        a
    );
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

static bool DrawDangerButton(const char* label, const ImVec2& size) {
    ImGui::PushStyleColor(ImGuiCol_Button, RgbA(0xEF, 0x53, 0x50, 0.90f));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, RgbA(0xE5, 0x39, 0x35, 1.00f));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, RgbA(0xC6, 0x28, 0x28, 1.00f));
    const bool clicked = ImGui::Button(label, size);
    ImGui::PopStyleColor(3);
    return clicked;
}

static void DrawFloatingToggle(SkinAnimMenuState& state) {
    ImGui::SetNextWindowPos(ImVec2(state.toggleBtnX, state.toggleBtnY), ImGuiCond_FirstUseEver);
    const ImGuiWindowFlags flags =
        ImGuiWindowFlags_NoDecoration |
        ImGuiWindowFlags_AlwaysAutoResize |
        ImGuiWindowFlags_NoSavedSettings |
        ImGuiWindowFlags_NoFocusOnAppearing |
        ImGuiWindowFlags_NoNav;

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(6.0f, 6.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 20.0f);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, RgbA(0x18, 0x1A, 0x1F, 0.85f));
    if (ImGui::Begin("##DamzSkinAnimToggle", nullptr, flags)) {
        const ImVec4 accent = state.menuOpen
            ? RgbA(0x26, 0xA6, 0x9A, 1.00f)
            : RgbA(0x2C, 0x31, 0x3A, 0.95f);
        ImGui::PushStyleColor(ImGuiCol_Button, accent);
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, RgbA(0x2B, 0xBB, 0xAD, 1.00f));
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, RgbA(0x00, 0x89, 0x7B, 1.00f));
        ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 16.0f);
        if (ImGui::Button(state.menuOpen ? " Anim X " : " Anim ", ImVec2(0.0f, 36.0f * state.uiScale))) {
            state.menuOpen = !state.menuOpen;
        }
        ImGui::PopStyleVar();
        ImGui::PopStyleColor(3);

        const ImVec2 pos = ImGui::GetWindowPos();
        state.toggleBtnX = pos.x;
        state.toggleBtnY = pos.y;
    }
    ImGui::End();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(2);
}

static void DrawMainTab(SkinAnimMenuState& state, const SkinAnimMenuCallbacks& callbacks) {
    ImGui::BeginChild("##MainCard", ImVec2(0.0f, 0.0f), true);

    if (ImGui::Checkbox("Aktifkan Custom Anim (Master)", &state.masterEnabled) && callbacks.onSettingsChanged) {
        callbacks.onSettingsChanged();
    }
    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();

    ImGui::TextDisabled("STATUS SKIN AKTIF");
    ImGui::Text("Model : %s (ID %d)", state.activeModelName.c_str(), state.activeModelIndex);
    if (state.customActive && !state.activePrivateBlock.empty()) {
        ImGui::TextColored(RgbA(0x26, 0xA6, 0x9A), "Status: Aktif (%s | slot %d | %u anim)",
                           state.activePrivateBlock.c_str(),
                           state.activeBlockIndex,
                           state.activeMappedAnims);
    } else {
        ImGui::TextDisabled("Status: Vanilla / Fallback");
    }

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();

    ImGui::TextDisabled("FILTER GERAKAN");
    if (!state.masterEnabled) {
        ImGui::BeginDisabled();
    }
    if (ImGui::Checkbox("Walk  (Jalan)", &state.redirectWalk) && callbacks.onSettingsChanged) {
        callbacks.onSettingsChanged();
    }
    if (ImGui::Checkbox("Run   (Lari)", &state.redirectRun) && callbacks.onSettingsChanged) {
        callbacks.onSettingsChanged();
    }
    if (ImGui::Checkbox("Sprint (Lari Cepat)", &state.redirectSprint) && callbacks.onSettingsChanged) {
        callbacks.onSettingsChanged();
    }
    if (ImGui::Checkbox("Idle  (Diam)", &state.redirectIdle) && callbacks.onSettingsChanged) {
        callbacks.onSettingsChanged();
    }
    if (!state.masterEnabled) {
        ImGui::EndDisabled();
    }

    ImGui::EndChild();
}

static void DrawCacheIfpTab(SkinAnimMenuState& state, const SkinAnimMenuCallbacks& callbacks) {
    ImGui::BeginChild("##CacheCard", ImVec2(0.0f, 0.0f), true);

    char sizeBuf[32] = {};
    FormatBytes(state.cacheTotalBytes, sizeBuf, sizeof(sizeBuf));

    ImGui::TextDisabled("CACHE TERSEMBUNYI (.prepared/)");
    ImGui::Text("Isi Cache: %u file (%s)", state.cacheFileCount, sizeBuf);
    ImGui::Checkbox("Auto-hapus file temp setelah load", &state.autoDeletePreparedAfterLoad);

    ImGui::Spacing();
    const float btnW = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x) * 0.5f;
    if (ImGui::Button("Force Reload", ImVec2(btnW, 0.0f)) && callbacks.onForceReload) {
        callbacks.onForceReload();
    }
    ImGui::SameLine();
    if (DrawDangerButton("Clear Cache", ImVec2(btnW, 0.0f)) && callbacks.onClearCache) {
        callbacks.onClearCache();
    }

    if (!state.lastStatusMessage.empty()) {
        ImGui::Spacing();
        ImGui::TextColored(RgbA(0x80, 0xCB, 0xC4), "%s", state.lastStatusMessage.c_str());
    }

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();

    ImGui::TextDisabled("FILE IFP TERDETEKSI (%zu)", state.detectedIfpFiles.size());
    if (ImGui::Button("Rescan Animations/", ImVec2(-1.0f, 0.0f)) && callbacks.onRescanIfps) {
        callbacks.onRescanIfps();
    }
    ImGui::Spacing();

    ImGui::BeginChild("##IfpList", ImVec2(0.0f, 0.0f), true);
    if (state.detectedIfpFiles.empty()) {
        ImGui::TextDisabled("Belum ada file .ifp ditemukan.");
    } else {
        for (const std::string& name : state.detectedIfpFiles) {
            ImGui::BulletText("%s", name.c_str());
        }
    }
    ImGui::EndChild();

    ImGui::EndChild();
}

static void DrawMemoryDebugTab(SkinAnimMenuState& state, const SkinAnimMenuCallbacks& callbacks) {
    ImGui::BeginChild("##DebugCard", ImVec2(0.0f, 0.0f), true);

    ImGui::TextDisabled("POOL ANIMASI GAME");
    const float blocksRatio = state.poolBlocksLimit > 0
        ? static_cast<float>(state.poolBlocksUsed) / static_cast<float>(state.poolBlocksLimit)
        : 0.0f;
    char blocksOverlay[48] = {};
    std::snprintf(blocksOverlay, sizeof(blocksOverlay), "Blocks: %d / %d",
                  state.poolBlocksUsed, state.poolBlocksLimit);
    ImGui::ProgressBar(blocksRatio, ImVec2(-1.0f, 0.0f), blocksOverlay);

    const float animsRatio = state.poolAnimsLimit > 0
        ? static_cast<float>(state.poolAnimsUsed) / static_cast<float>(state.poolAnimsLimit)
        : 0.0f;
    char animsOverlay[48] = {};
    std::snprintf(animsOverlay, sizeof(animsOverlay), "Anims: %d / %d",
                  state.poolAnimsUsed, state.poolAnimsLimit);
    ImGui::ProgressBar(animsRatio, ImVec2(-1.0f, 0.0f), animsOverlay);

    ImGui::Spacing();
    ImGui::SliderInt("Delay Unload (frame)", &state.unloadDelayFrames, 60, 600);
    ImGui::TextDisabled("AnimBlock probe: bLoaded=%u, usRefs=%u",
                        static_cast<unsigned>(state.probeLoaded),
                        static_cast<unsigned>(state.probeRefs));

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();

    ImGui::TextDisabled("REDIRECT TERAKHIR");
    ImGui::Text("group=%d | animId=%d | flags=0x%X",
                state.lastRedirectGroup,
                state.lastRedirectAnimId,
                static_cast<unsigned>(state.lastRedirectFlags));
    ImGui::Text("tplOk=%d | tagged=%d",
                state.lastRedirectTplOk ? 1 : 0,
                state.lastRedirectTagged ? 1 : 0);

    ImGui::Spacing();
    ImGui::Checkbox("Verbose Logging", &state.verboseLogging);
    const float halfW = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x) * 0.5f;
    if (ImGui::Button("Clear Log", ImVec2(halfW, 0.0f)) && callbacks.onClearLog) {
        callbacks.onClearLog();
    }
    ImGui::SameLine();
    if (ImGui::Button("Save Config", ImVec2(halfW, 0.0f)) && callbacks.onSaveConfig) {
        callbacks.onSaveConfig();
    }

    ImGui::EndChild();
}

} // namespace

void ApplyMaterialFlatTheme(float uiScale) {
    ImGuiStyle& style = ImGui::GetStyle();
    style.WindowPadding = ImVec2(12.0f, 12.0f);
    style.FramePadding = ImVec2(12.0f, 8.0f);
    style.ItemSpacing = ImVec2(10.0f, 8.0f);
    style.ItemInnerSpacing = ImVec2(8.0f, 6.0f);
    style.ScrollbarSize = 18.0f;
    style.GrabMinSize = 16.0f;

    style.WindowBorderSize = 1.0f;
    style.ChildBorderSize = 0.0f;
    style.PopupBorderSize = 1.0f;
    style.FrameBorderSize = 0.0f;
    style.TabBorderSize = 0.0f;

    style.WindowRounding = 10.0f;
    style.ChildRounding = 8.0f;
    style.FrameRounding = 6.0f;
    style.PopupRounding = 8.0f;
    style.ScrollbarRounding = 6.0f;
    style.GrabRounding = 6.0f;
    style.TabRounding = 6.0f;

    ImVec4* c = style.Colors;
    c[ImGuiCol_Text] = RgbA(0xEC, 0xEF, 0xF1);
    c[ImGuiCol_TextDisabled] = RgbA(0x90, 0xA4, 0xAE);
    c[ImGuiCol_WindowBg] = RgbA(0x18, 0x1A, 0x1F, 0.94f);
    c[ImGuiCol_ChildBg] = RgbA(0x22, 0x25, 0x2C, 1.00f);
    c[ImGuiCol_PopupBg] = RgbA(0x1F, 0x22, 0x28, 0.98f);
    c[ImGuiCol_Border] = RgbA(0x2E, 0x33, 0x3D, 0.85f);
    c[ImGuiCol_BorderShadow] = ImVec4(0.0f, 0.0f, 0.0f, 0.0f);

    c[ImGuiCol_FrameBg] = RgbA(0x2C, 0x31, 0x3A, 1.00f);
    c[ImGuiCol_FrameBgHovered] = RgbA(0x36, 0x3C, 0x47, 1.00f);
    c[ImGuiCol_FrameBgActive] = RgbA(0x3F, 0x46, 0x54, 1.00f);

    c[ImGuiCol_TitleBg] = RgbA(0x14, 0x16, 0x1A, 1.00f);
    c[ImGuiCol_TitleBgActive] = RgbA(0x1B, 0x1E, 0x24, 1.00f);
    c[ImGuiCol_TitleBgCollapsed] = RgbA(0x14, 0x16, 0x1A, 0.75f);

    c[ImGuiCol_ScrollbarBg] = RgbA(0x18, 0x1A, 0x1F, 0.60f);
    c[ImGuiCol_ScrollbarGrab] = RgbA(0x45, 0x4C, 0x59, 1.00f);
    c[ImGuiCol_ScrollbarGrabHovered] = RgbA(0x54, 0x5D, 0x6D, 1.00f);
    c[ImGuiCol_ScrollbarGrabActive] = RgbA(0x26, 0xA6, 0x9A, 1.00f);

    // Single flat teal accent
    c[ImGuiCol_CheckMark] = RgbA(0x26, 0xA6, 0x9A);
    c[ImGuiCol_SliderGrab] = RgbA(0x26, 0xA6, 0x9A);
    c[ImGuiCol_SliderGrabActive] = RgbA(0x2B, 0xBB, 0xAD);
    c[ImGuiCol_PlotHistogram] = RgbA(0x26, 0xA6, 0x9A);

    c[ImGuiCol_Button] = RgbA(0x26, 0xA6, 0x9A, 0.88f);
    c[ImGuiCol_ButtonHovered] = RgbA(0x2B, 0xBB, 0xAD, 1.00f);
    c[ImGuiCol_ButtonActive] = RgbA(0x00, 0x89, 0x7B, 1.00f);

    c[ImGuiCol_Header] = RgbA(0x26, 0xA6, 0x9A, 0.35f);
    c[ImGuiCol_HeaderHovered] = RgbA(0x26, 0xA6, 0x9A, 0.55f);
    c[ImGuiCol_HeaderActive] = RgbA(0x26, 0xA6, 0x9A, 0.75f);

    c[ImGuiCol_Separator] = RgbA(0x32, 0x37, 0x42, 0.85f);
    c[ImGuiCol_Tab] = RgbA(0x22, 0x25, 0x2C, 1.00f);
    c[ImGuiCol_TabHovered] = RgbA(0x2B, 0xBB, 0xAD, 0.70f);
#if defined(IMGUI_VERSION_NUM) && IMGUI_VERSION_NUM >= 19090
    c[ImGuiCol_TabSelected] = RgbA(0x26, 0xA6, 0x9A, 0.90f);
#else
    c[ImGuiCol_TabActive] = RgbA(0x26, 0xA6, 0x9A, 0.90f);
#endif

    if (uiScale > 0.5f && uiScale <= 2.5f) {
        style.ScaleAllSizes(uiScale);
    }
}

void DrawSkinAnimMenu(SkinAnimMenuState& state, const SkinAnimMenuCallbacks& callbacks) {
    DrawFloatingToggle(state);
    if (!state.menuOpen) return;

    ImGui::SetNextWindowSize(ImVec2(430.0f * state.uiScale, 360.0f * state.uiScale),
                             ImGuiCond_FirstUseEver);
    if (ImGui::Begin("DamzSkinAnimation", &state.menuOpen, ImGuiWindowFlags_NoCollapse)) {
        if (ImGui::BeginTabBar("##SkinAnimTabs")) {
            if (ImGui::BeginTabItem("Utama")) {
                DrawMainTab(state, callbacks);
                ImGui::EndTabItem();
            }
            if (ImGui::BeginTabItem("Cache & IFP")) {
                DrawCacheIfpTab(state, callbacks);
                ImGui::EndTabItem();
            }
            if (ImGui::BeginTabItem("Memory & Debug")) {
                DrawMemoryDebugTab(state, callbacks);
                ImGui::EndTabItem();
            }
            ImGui::EndTabBar();
        }
    }
    ImGui::End();
}

} // namespace damz::ui
