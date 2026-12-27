#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace damz::ui {

struct SkinAnimMenuState {
    // Window / HUD control
    bool menuOpen = false;
    float uiScale = 1.0f;
    float toggleBtnX = 24.0f;
    float toggleBtnY = 140.0f;

    // Main toggles
    bool masterEnabled = true;
    bool redirectWalk = true;
    bool redirectRun = true;
    bool redirectSprint = true;
    bool redirectIdle = true;

    // Active skin info
    int32_t activeModelIndex = -1;
    std::string activeModelName = "none";
    std::string activePrivateBlock;
    int32_t activeBlockIndex = -1;
    uint32_t activeMappedAnims = 0;
    bool customActive = false;

    // Cache (.prepared/) & IFP inventory
    bool autoDeletePreparedAfterLoad = true;
    uint32_t cacheFileCount = 0;
    uint64_t cacheTotalBytes = 0;
    std::vector<std::string> detectedIfpFiles;
    std::string selectedSkin;
    int32_t playerModelId = -1;
    std::string playerModelName;
    std::string lastStatusMessage;

    // Memory / Pool stats
    int32_t poolBlocksUsed = 0;
    int32_t poolBlocksLimit = 180;
    int32_t poolAnimsUsed = 0;
    int32_t poolAnimsLimit = 2500;
    int unloadDelayFrames = 180;
    uint16_t probeLoaded = 0;
    uint16_t probeRefs = 0;

    // Last locomotion redirect diagnostics
    bool verboseLogging = false;
    int lastRedirectGroup = -1;
    int lastRedirectAnimId = -1;
    uint16_t lastRedirectFlags = 0;
    bool lastRedirectTplOk = false;
    bool lastRedirectTagged = false;
};

struct SkinAnimMenuCallbacks {
    std::function<void()> onRescanIfps;
    std::function<void()> onForceReload;
    std::function<void()> onClearCache;
    std::function<void()> onClearLog;
    std::function<void()> onSaveConfig;
    std::function<void(int)> onLanguageChanged;
    std::function<void()> onSettingsChanged;
    std::function<void(const std::string&)> onSkinSelected;
    std::function<void(int, const std::string&)> onPlayerModelSelected;
};

// Applies a minimalist dark Material Flat theme tuned for Android touchscreens.
void ApplyMaterialFlatTheme(float uiScale = 1.0f);
void SetInterfaceLanguage(int language);

// Draws the floating toggle pill and (when open) the 3-tab DamzSkinAnimation menu.
void DrawSkinAnimMenu(SkinAnimMenuState& state, const SkinAnimMenuCallbacks& callbacks);

} // namespace damz::ui
