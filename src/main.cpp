#include <mod/amlmod.h>
#include <android/log.h>
#include <algorithm>
#include <fcntl.h>
#include <errno.h>
#include <limits.h>
#include <stdarg.h>
#include <stdio.h>
#include <string>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <stdint.h>
#include <atomic>
#include "SkinNameResolver.h"
#include "IFPInspector.h"
#include "IFPBlockRewriter.h"
#include "ImGuiOverlay.h"
#include <plugin-sdk/game_sa/Events.h>
#include "AnimationPoolBudget.h"
#include <vector>
#include <unordered_map>
#include <unordered_set>
#include <initializer_list>

#define LOG_TAG "DamzSkinAnimation"

MYMOD(net.damz.skinanimation64, DamzSkinAnimation, 0.7.5, DamzMods)

static SkinNameResolver g_skinResolver;
static char g_logPath[PATH_MAX] = {};
static bool g_fileLogInitialized = false;

// In-game overlay state. Rendering is driven from the EGL swap hook so ImGui
// runs while the game's GL context is current.
static damz::ui::SkinAnimMenuState g_uiState;
static std::atomic<bool> g_uiMasterEnabled{true};
static std::atomic<bool> g_uiWalkEnabled{true};
static std::atomic<bool> g_uiRunEnabled{true};
static std::atomic<bool> g_uiSprintEnabled{true};
static std::atomic<bool> g_uiIdleEnabled{true};

static char g_settingsPath[PATH_MAX] = {};
static int g_preferredLanguage = 0;
static std::atomic<int> g_pendingPlayerModelId{-1};
static std::atomic<bool> g_restorePlayerModelOnStartup{false};
static unsigned int g_playerStableFrames = 0;
static int g_playerModelInFlightId = -1;
static void* g_playerModelInFlightPed = nullptr;
static unsigned int g_playerModelVerifyFrames = 0;
static unsigned int g_playerModelApplyAttempts = 0;
static bool g_loggedPlayerModelSymbolsUnavailable = false;
static unsigned int g_savedModelMismatchFrames = 0;
static int g_savedModelMismatchObserved = -1;
static bool g_loggedPlayerWorldReset = false;

static bool InitializeSettingsPath() {
    if (!aml) return false;
    const char* bases[] = { aml->GetAndroidDataPath(), aml->GetConfigPath(), aml->GetDataPath() };
    for (const char* base : bases) {
        if (!base || !*base) continue;
        char directory[PATH_MAX];
        const int n = snprintf(directory, sizeof(directory), "%s/DamzMods/SkinAnimation", base);
        if (n <= 0 || static_cast<size_t>(n) >= sizeof(directory)) continue;
        if (!aml->CreateDirRecursive(directory)) continue;
        const int p = snprintf(g_settingsPath, sizeof(g_settingsPath), "%s/settings.ini", directory);
        if (p > 0 && static_cast<size_t>(p) < sizeof(g_settingsPath)) return true;
    }
    return false;
}

static void SaveAllPreferences() {
    if (!g_settingsPath[0] && !InitializeSettingsPath()) {
        __android_log_print(ANDROID_LOG_WARN, LOG_TAG, "Cannot create settings path; preferences were not saved.");
        return;
    }

    char temporary[PATH_MAX];
    const int n = snprintf(temporary, sizeof(temporary), "%s.tmp", g_settingsPath);
    if (n <= 0 || static_cast<size_t>(n) >= sizeof(temporary)) return;

    FILE* file = fopen(temporary, "w");
    if (!file) {
        __android_log_print(ANDROID_LOG_WARN, LOG_TAG, "Cannot open settings file for writing (errno=%d).", errno);
        return;
    }

    const int language = g_preferredLanguage;
    fprintf(file, "language=%d\n", language == 1 ? 1 : 0);
    if (!g_uiState.selectedSkin.empty())
        fprintf(file, "selected_skin=%s\n", g_uiState.selectedSkin.c_str());
    if (g_uiState.playerModelId >= 0)
        fprintf(file, "player_model_id=%d\n", g_uiState.playerModelId);
    fprintf(file, "master_enabled=%d\n", g_uiState.masterEnabled ? 1 : 0);
    fprintf(file, "redirect_walk=%d\n", g_uiState.redirectWalk ? 1 : 0);
    fprintf(file, "redirect_run=%d\n", g_uiState.redirectRun ? 1 : 0);
    fprintf(file, "redirect_sprint=%d\n", g_uiState.redirectSprint ? 1 : 0);
    fprintf(file, "redirect_idle=%d\n", g_uiState.redirectIdle ? 1 : 0);
    fprintf(file, "auto_delete_prepared=%d\n",
            g_uiState.autoDeletePreparedAfterLoad ? 1 : 0);

    const bool ok = fflush(file) == 0;
    const int closeResult = fclose(file);
    if (!ok || closeResult != 0 || rename(temporary, g_settingsPath) != 0) {
        unlink(temporary);
        __android_log_print(ANDROID_LOG_WARN, LOG_TAG, "Failed to commit preferences (errno=%d).", errno);
        return;
    }
    __android_log_print(ANDROID_LOG_INFO, LOG_TAG, "Skin Animation preferences saved.");
}

static void LoadPreferences() {
    if (!g_settingsPath[0] && !InitializeSettingsPath()) {
        __android_log_print(ANDROID_LOG_WARN, LOG_TAG, "Settings path unavailable; using default preferences.");
        return;
    }

    FILE* file = fopen(g_settingsPath, "r");
    if (!file) {
        __android_log_print(ANDROID_LOG_INFO, LOG_TAG, "No saved preferences; using defaults.");
        return;
    }

    char line[160] = {};
    char selectedSkin[96] = {};
    int language = 0;
    int playerModelId = -1;
    int value = 0;
    while (fgets(line, sizeof(line), file)) {
        if (sscanf(line, "language=%d", &language) == 1) continue;
        if (sscanf(line, "selected_skin=%95s", selectedSkin) == 1) {
            g_uiState.selectedSkin = selectedSkin;
            continue;
        }
        if (sscanf(line, "player_model_id=%d", &playerModelId) == 1) continue;
        if (sscanf(line, "master_enabled=%d", &value) == 1) {
            g_uiState.masterEnabled = value != 0; continue;
        }
        if (sscanf(line, "redirect_walk=%d", &value) == 1) {
            g_uiState.redirectWalk = value != 0; continue;
        }
        if (sscanf(line, "redirect_run=%d", &value) == 1) {
            g_uiState.redirectRun = value != 0; continue;
        }
        if (sscanf(line, "redirect_sprint=%d", &value) == 1) {
            g_uiState.redirectSprint = value != 0; continue;
        }
        if (sscanf(line, "redirect_idle=%d", &value) == 1) {
            g_uiState.redirectIdle = value != 0; continue;
        }
        if (sscanf(line, "auto_delete_prepared=%d", &value) == 1) {
            g_uiState.autoDeletePreparedAfterLoad = value != 0; continue;
        }
    }
    fclose(file);

    g_preferredLanguage = language == 1 ? 1 : 0;
    if (playerModelId >= 0 && playerModelId <= 311 && playerModelId != 74) {
        g_uiState.playerModelId = playerModelId;
        g_pendingPlayerModelId.store(playerModelId, std::memory_order_relaxed);
        g_restorePlayerModelOnStartup.store(true, std::memory_order_relaxed);
        __android_log_print(ANDROID_LOG_INFO, LOG_TAG,
            "Saved player model ID %d restored from settings; waiting for the game world to initialize.", playerModelId);
    }
    damz::ui::SetInterfaceLanguage(g_preferredLanguage);
    __android_log_print(ANDROID_LOG_INFO, LOG_TAG,
        "Preferences loaded: language=%s, master=%d, walk=%d, run=%d, sprint=%d, idle=%d, auto-delete=%d.",
        language == 1 ? "Bahasa Indonesia" : "English",
        g_uiState.masterEnabled ? 1 : 0, g_uiState.redirectWalk ? 1 : 0,
        g_uiState.redirectRun ? 1 : 0, g_uiState.redirectSprint ? 1 : 0,
        g_uiState.redirectIdle ? 1 : 0,
        g_uiState.autoDeletePreparedAfterLoad ? 1 : 0);
}

static void ApplyOverlaySettings() {
    g_uiMasterEnabled.store(g_uiState.masterEnabled, std::memory_order_relaxed);
    g_uiWalkEnabled.store(g_uiState.redirectWalk, std::memory_order_relaxed);
    g_uiRunEnabled.store(g_uiState.redirectRun, std::memory_order_relaxed);
    g_uiSprintEnabled.store(g_uiState.redirectSprint, std::memory_order_relaxed);
    g_uiIdleEnabled.store(g_uiState.redirectIdle, std::memory_order_relaxed);
}

static damz::ui::SkinAnimMenuCallbacks g_uiCallbacks = [] {
    damz::ui::SkinAnimMenuCallbacks callbacks;
    callbacks.onSettingsChanged = [] { ApplyOverlaySettings(); SaveAllPreferences(); };
    callbacks.onLanguageChanged = [](int language) { g_preferredLanguage = language == 1 ? 1 : 0; SaveAllPreferences(); };
    callbacks.onSkinSelected = [](const std::string&) { SaveAllPreferences(); };
    callbacks.onPlayerModelSelected = [](int modelId, const std::string& modelName) {
        if (modelId < 0 || modelId > 311 || modelId == 74) return;
        g_uiState.playerModelId = modelId;
        g_uiState.playerModelName = modelName;
        g_uiState.lastStatusMessage = "Skin #" + std::to_string(modelId) + " (" + modelName + ") queued for player model change.";
        g_pendingPlayerModelId.store(modelId, std::memory_order_relaxed);
        g_restorePlayerModelOnStartup.store(false, std::memory_order_relaxed);
        g_playerModelInFlightId = -1;
        g_playerModelInFlightPed = nullptr;
        g_playerModelVerifyFrames = 0;
        g_playerModelApplyAttempts = 0;
        SaveAllPreferences();
    };
    callbacks.onSaveConfig = [] { SaveAllPreferences(); };
    return callbacks;
}();
static bool g_skinAnimUiInitialized = false;

static void EnsureSkinAnimationUI() {
    // Called from RenderWare init and drawing events. InitializeOverlay is idempotent
    // while healthy, and retries after the backend's reset callback marks it stale.
    ApplyOverlaySettings();
    g_skinAnimUiInitialized =
        damz::ui::InitializeOverlay(&g_uiState, &g_uiCallbacks);
}

static void ShutdownSkinAnimationUI() {
    damz::ui::ShutdownOverlay();
    g_skinAnimUiInitialized = false;
}

// The matching Android 2.10 source calls CGame::Process() from Idle().
// Observe the local player only after the original game process function returns.
using GameProcessFn = void (*)();
using FindPlayerPedFn = void* (*)(int);
static void* g_originalGameProcess = nullptr;
static FindPlayerPedFn g_findPlayerPed = nullptr;
static void* g_lastObservedPlayer = nullptr;
static bool g_loggedNullPlayer = false;
static uintptr_t g_modelInfoTable = 0;
static size_t g_modelInfoTableSize = 0;
static uintptr_t g_numAnimationsAddress = 0;
static uintptr_t g_numAnimBlocksAddress = 0;
static size_t g_numAnimationsSymbolSize = 0;
static size_t g_numAnimBlocksSymbolSize = 0;
static uintptr_t g_clumpOffsetAddress = 0;
static size_t g_clumpOffsetSymbolSize = 0;
static int16_t g_lastObservedModelIndex = -1;
static std::string g_lastObservedModelName;
static bool g_loggedModelReadFailure = false;
static unsigned int g_modelProbeFrames = 0;

struct RwMemory {
    uint8_t* start;
    uint32_t length;
};

static constexpr int kRwStreamMemory = 3;
static constexpr int kRwStreamRead = 1;
static constexpr size_t kMaxPrivateIfpBytes = 64u * 1024u * 1024u;

using RwStreamOpenFn = void* (*)(int, int, const void*);
using RwStreamCloseFn = int (*)(void*, void*);
using LoadAnimFileStreamFn = void (*)(void*, bool, const char (*)[32]);
using GetAnimationBlockFn = void* (*)(const char*);
using GetAnimationBlockIndexFn = int (*)(const char*);
using GetAnimationByBlockFn = void* (*)(const char*, const void*);
using AddAnimBlockRefFn = void (*)(int);
using RemoveAnimBlockRefFn = void (*)(int);
using RemoveAnimBlockFn = void (*)(int);
using BlendAnimationHierFn = void* (*)(void*, void*, int, float);
using AddAnimationHierFn = void* (*)(void*, void*, int);
using StreamingVoidFn = void (*)();
using StreamingRequestModelFn = void (*)(int, int);
using StreamingLoadRequestedFn = void (*)(bool);
using PedDeleteRwObjectFn = void (*)(void*);
using PedSetModelIndexFn = void (*)(void*, unsigned int);

static StreamingRequestModelFn g_streamingRequestModel = nullptr;
static StreamingLoadRequestedFn g_streamingLoadRequested = nullptr;
static PedDeleteRwObjectFn g_pedDeleteRwObject = nullptr;
static PedSetModelIndexFn g_pedSetModelIndex = nullptr;

static RwStreamOpenFn g_rwStreamOpen = nullptr;
static RwStreamCloseFn g_rwStreamClose = nullptr;
static LoadAnimFileStreamFn g_loadAnimFile = nullptr;
static GetAnimationBlockFn g_getAnimBlock = nullptr;
static GetAnimationBlockIndexFn g_getAnimBlockIndex = nullptr;
static GetAnimationByBlockFn g_getAnimationByBlock = nullptr;
static AddAnimBlockRefFn g_addAnimBlockRef = nullptr;
static RemoveAnimBlockRefFn g_removeAnimBlockRef = nullptr;
static RemoveAnimBlockFn g_removeAnimBlock = nullptr;
static BlendAnimationHierFn g_blendAnimationHier = nullptr;
static AddAnimationHierFn g_addAnimationHier = nullptr;
static StreamingVoidFn g_imGonnaUseStreamingMemory = nullptr;
static StreamingVoidFn g_haveUsedStreamingMemory = nullptr;
static std::vector<std::string> g_loadedPrivateBlocks;
static std::unordered_set<std::string> g_unloadedPrivateBlocks;
using BlendAnimationGroupFn = void* (*)(void*, int, int, float);
using AddAnimationGroupFn = void* (*)(void*, int, int);
using AddAnimationAndSyncGroupFn = void* (*)(void*, void*, int, int);
using GetAnimAssociationByIdFn = void* (*)(int, int);

static void* g_vanillaPedBlock = nullptr;
static void* g_activeCustomBlock = nullptr;
static int g_activeCustomBlockIndex = -1;
static std::string g_activeCustomBlockName;
static std::string g_activeCustomModel;

struct PendingBlockUnload {
    std::string blockName;
    std::string modelName;
    int blockIndex;
    unsigned int remainingFrames;
};
static std::vector<PendingBlockUnload> g_pendingUnloads;
static void* g_lastVerifiedPlayerClump = nullptr;
static void* g_originalBlendAnimationHier = nullptr;
static void* g_originalBlendAnimationGroup = nullptr;
static void* g_originalAddAnimationGroup = nullptr;
static void* g_originalAddAnimationAndSyncGroup = nullptr;
static GetAnimAssociationByIdFn g_getAnimAssociationById = nullptr;

// Runtime-verified byte offset of m_pHierarchy inside the static/template
// association returned by CAnimManager::GetAnimAssociation(AssocGroupId, AnimationId).
// Verified twice on GTA SA Android 2.10 ARM64 (Build #129): offset=24.
static size_t __attribute__((unused)) g_assocHierOffset = 24u;
static bool __attribute__((unused)) g_assocHierOffsetKnown = true;
static int g_groupSwapDepth = 0;

// Cached writable address range for template association slots so the hot hook
// path NEVER opens /proc/self/maps repeatedly (which causes severe stalls/freezes).
static uintptr_t g_cachedRwStart = 0;
static uintptr_t g_cachedRwEnd = 0;

// Maps vanilla CAnimBlendHierarchy* (from "ped") -> custom CAnimBlendHierarchy*
// for each loaded private block, keyed by block name.
using HierarchyMap = std::unordered_map<const void*, void*>;
static std::unordered_map<std::string, HierarchyMap> g_blockHierarchyMaps;
static std::unordered_map<std::string, std::vector<std::string>> g_modelPrivateBlocks;
static HierarchyMap g_activePackageHierarchyMap;
// Active package maps point to hierarchies held by all private IFP blocks for one model.
static const HierarchyMap* g_activeHierarchyMap = nullptr;
// Safe locomotion map for walk-style groups (e.g. group=56 woman/busywoman).
// Keyed by GTA SA global AnimationId: 0=walk, 1=run, 2=sprint, 3=idle, 5=walk_start.
using LocomotionMap = std::unordered_map<int, void*>;
static std::unordered_map<std::string, LocomotionMap> g_blockLocomotionMaps;
static LocomotionMap g_activePackageLocomotionMap;
static const LocomotionMap* g_activeLocomotionMap = nullptr;
static unsigned int g_loggedReplacedCount = 0;
static unsigned int g_loggedGroupBlendCount = 0;
static unsigned int g_loggedGroupAddCount = 0;
static unsigned int g_loggedGroupSyncCount = 0;
static unsigned int g_loggedGroupSwapPerId[6] = {0, 0, 0, 0, 0, 0};
static bool g_loggedAssocLayoutProbe = false;

static void WritePluginLog(int priority, const char* level, const char* format, ...);
static bool SafeReadMemory(void* destination, const void* source, size_t size);

static void LogAnimationPoolCapacity(uint32_t requiredHierarchies, const std::string& modelName) {
    // The game globals are read-only telemetry. Refuse to read unless the
    // dynamic symbol metadata reports the exact scalar width expected.
    if (!g_numAnimationsAddress || !g_numAnimBlocksAddress ||
        g_numAnimationsSymbolSize != sizeof(int32_t) ||
        g_numAnimBlocksSymbolSize != sizeof(int32_t)) {
        WritePluginLog(ANDROID_LOG_WARN, "WARN",
            "Animation-pool capacity preflight unavailable for %s: counter symbols or exact 4-byte symbol sizes are missing; native load remains disabled.",
            modelName.c_str());
        return;
    }

    int32_t usedHierarchies = -1;
    int32_t usedBlocks = -1;
    if (!SafeReadMemory(&usedHierarchies, reinterpret_cast<const void*>(g_numAnimationsAddress), sizeof(usedHierarchies)) ||
        !SafeReadMemory(&usedBlocks, reinterpret_cast<const void*>(g_numAnimBlocksAddress), sizeof(usedBlocks))) {
        WritePluginLog(ANDROID_LOG_WARN, "WARN",
            "Animation-pool capacity preflight could not safely read counters for %s; native load remains disabled.",
            modelName.c_str());
        return;
    }

    std::string reason;
    if (CanFitPrivateIFP(usedBlocks, usedHierarchies, requiredHierarchies, &reason)) {
        WritePluginLog(ANDROID_LOG_INFO, "INFO",
            "Read-only animation-pool capacity estimate passed for %s: blocks=%d/%d, hierarchies=%d+%u/%d. Estimate conservatively assumes a new private block; no game memory was modified.",
            modelName.c_str(), usedBlocks, kMaxAnimBlocks, usedHierarchies,
            requiredHierarchies, kMaxAnimHierarchies);
    } else {
        WritePluginLog(ANDROID_LOG_WARN, "WARN",
            "Read-only animation-pool capacity estimate blocked %s: blocks=%d/%d, hierarchies=%d, requested=%u/%d; reason=%s. No game memory was modified.",
            modelName.c_str(), usedBlocks, kMaxAnimBlocks, usedHierarchies,
            requiredHierarchies, kMaxAnimHierarchies, reason.c_str());
    }
}

// Check /proc/self/maps before reading a game-owned address. Android heap pointers
// may carry a top-byte tag; strip it only for the mapping-range comparison.
static bool IsReadableRange(const void* pointer, size_t size) {
    if (!pointer || size == 0) return false;
    const uintptr_t taggedAddress = reinterpret_cast<uintptr_t>(pointer);
    const uintptr_t address = taggedAddress & static_cast<uintptr_t>(0x00FFFFFFFFFFFFFFULL);
    if (!address || address > UINTPTR_MAX - size) return false;
    const uintptr_t rangeEnd = address + size;

    FILE* maps = fopen("/proc/self/maps", "r");
    if (!maps) return false;

    bool readable = false;
    char line[512];
    while (fgets(line, sizeof(line), maps)) {
        unsigned long long start = 0, end = 0;
        char permissions[5] = {};
        if (sscanf(line, "%llx-%llx %4s", &start, &end, permissions) == 3 &&
            permissions[0] == 'r' &&
            address >= static_cast<uintptr_t>(start) &&
            rangeEnd <= static_cast<uintptr_t>(end)) {
            readable = true;
            break;
        }
    }
    fclose(maps);
    return readable;
}

// Read-only address cache for the static animation-association templates used by
// locomotion hooks. Those hooks can run many times per frame; reopening and parsing
// /proc/self/maps for every association lookup was avoidable hot-path I/O. These
// mappings belong to libGTASA and remain stable for the lifetime of this process.
struct CachedReadableRange {
    uintptr_t start;
    uintptr_t end;
};
static CachedReadableRange g_cachedReadableRanges[8] = {};
static size_t g_cachedReadableRangeCount = 0;

static bool IsStaticReadableRangeCached(const void* pointer, size_t size) {
    if (!pointer || size == 0) return false;
    const uintptr_t taggedAddress = reinterpret_cast<uintptr_t>(pointer);
    const uintptr_t address = taggedAddress & static_cast<uintptr_t>(0x00FFFFFFFFFFFFFFULL);
    if (!address || address > UINTPTR_MAX - size) return false;
    const uintptr_t rangeEnd = address + size;

    for (size_t i = 0; i < g_cachedReadableRangeCount; ++i) {
        const CachedReadableRange& cached = g_cachedReadableRanges[i];
        if (address >= cached.start && rangeEnd <= cached.end) return true;
    }

    FILE* maps = fopen("/proc/self/maps", "r");
    if (!maps) return false;

    bool readable = false;
    char line[512];
    while (fgets(line, sizeof(line), maps)) {
        unsigned long long start = 0, end = 0;
        char permissions[5] = {};
        if (sscanf(line, "%llx-%llx %4s", &start, &end, permissions) == 3 &&
            permissions[0] == 'r' &&
            address >= static_cast<uintptr_t>(start) &&
            rangeEnd <= static_cast<uintptr_t>(end)) {
            readable = true;
            const CachedReadableRange found{
                static_cast<uintptr_t>(start), static_cast<uintptr_t>(end)
            };
            if (g_cachedReadableRangeCount < 8) {
                g_cachedReadableRanges[g_cachedReadableRangeCount++] = found;
            } else {
                // Small fixed cache; replace the oldest entry without allocating.
                for (size_t i = 1; i < 8; ++i) g_cachedReadableRanges[i - 1] = g_cachedReadableRanges[i];
                g_cachedReadableRanges[7] = found;
            }
            break;
        }
    }
    fclose(maps);
    return readable;
}

static bool __attribute__((unused)) IsWritableRange(const void* pointer, size_t size) {
    if (!pointer || size == 0) return false;
    const uintptr_t taggedAddress = reinterpret_cast<uintptr_t>(pointer);
    const uintptr_t address = taggedAddress & static_cast<uintptr_t>(0x00FFFFFFFFFFFFFFULL);
    if (!address || address > UINTPTR_MAX - size) return false;
    const uintptr_t rangeEnd = address + size;

    FILE* maps = fopen("/proc/self/maps", "r");
    if (!maps) return false;

    bool writable = false;
    char line[512];
    while (fgets(line, sizeof(line), maps)) {
        unsigned long long start = 0, end = 0;
        char permissions[5] = {};
        if (sscanf(line, "%llx-%llx %4s", &start, &end, permissions) == 3 &&
            permissions[0] == 'r' && permissions[1] == 'w' &&
            address >= static_cast<uintptr_t>(start) &&
            rangeEnd <= static_cast<uintptr_t>(end)) {
            writable = true;
            break;
        }
    }
    fclose(maps);
    return writable;
}

static bool __attribute__((unused)) IsSlotWritableCached(const void* pointer, size_t size) {
    if (!pointer || size == 0) return false;
    const uintptr_t addr = reinterpret_cast<uintptr_t>(pointer) & static_cast<uintptr_t>(0x00FFFFFFFFFFFFFFULL);
    if (!addr || addr > UINTPTR_MAX - size) return false;
    const uintptr_t end = addr + size;
    if (g_cachedRwStart && addr >= g_cachedRwStart && end <= g_cachedRwEnd) {
        return true;
    }

    FILE* maps = fopen("/proc/self/maps", "r");
    if (!maps) return false;
    bool writable = false;
    char line[512];
    while (fgets(line, sizeof(line), maps)) {
        unsigned long long start = 0, rangeEnd = 0;
        char perms[5] = {};
        if (sscanf(line, "%llx-%llx %4s", &start, &rangeEnd, perms) == 3 &&
            perms[0] == 'r' && perms[1] == 'w' &&
            addr >= static_cast<uintptr_t>(start) &&
            end <= static_cast<uintptr_t>(rangeEnd)) {
            g_cachedRwStart = static_cast<uintptr_t>(start);
            g_cachedRwEnd = static_cast<uintptr_t>(rangeEnd);
            writable = true;
            break;
        }
    }
    fclose(maps);
    return writable;
}

static bool SafeReadMemory(void* destination, const void* source, size_t size) {
    if (!destination || !IsReadableRange(source, size)) return false;
    memcpy(destination, source, size);
    return true;
}

static std::string MakePrivateBlockName(const std::string& modelName, const std::string& sourcePath) {
    uint32_t hash = 2166136261u;
    const std::string seed = modelName + "|" + sourcePath;
    for (unsigned char ch : seed) {
        const unsigned char upper = (ch >= 'a' && ch <= 'z')
            ? static_cast<unsigned char>(ch - 'a' + 'A') : ch;
        hash ^= upper;
        hash *= 16777619u;
    }
    std::string prefix;
    for (unsigned char ch : modelName) {
        const unsigned char upper = (ch >= 'a' && ch <= 'z')
            ? static_cast<unsigned char>(ch - 'a' + 'A') : ch;
        if (prefix.size() < 6 &&
            ((upper >= 'A' && upper <= 'Z') || (upper >= '0' && upper <= '9') || upper == '_'))
            prefix.push_back(static_cast<char>(upper));
    }
    if (prefix.empty()) prefix = "SKIN";
    char suffix[9] = {};
    snprintf(suffix, sizeof(suffix), "%08X", static_cast<unsigned int>(hash));
    // D + at most 6 model characters + 8 hash digits = 15 bytes.
    return std::string("D") + prefix + suffix;
}

static std::string NormalizeModelKey(const std::string& modelName) {
    std::string key = modelName;
    for (char& ch : key) {
        const unsigned char c = static_cast<unsigned char>(ch);
        if (c >= 'a' && c <= 'z') ch = static_cast<char>(c - 'a' + 'A');
    }
    return key;
}

static void RegisterModelPrivateBlock(const std::string& modelName,
                                      const std::string& blockName) {
    auto& blocks = g_modelPrivateBlocks[NormalizeModelKey(modelName)];
    if (std::find(blocks.begin(), blocks.end(), blockName) == blocks.end())
        blocks.push_back(blockName);
}

static void ActivateModelPrivatePackage(const std::string& modelName) {
    g_activePackageHierarchyMap.clear();
    g_activePackageLocomotionMap.clear();

    const auto package = g_modelPrivateBlocks.find(NormalizeModelKey(modelName));
    if (package != g_modelPrivateBlocks.end()) {
        for (const std::string& blockName : package->second) {
            const auto hierarchy = g_blockHierarchyMaps.find(blockName);
            if (hierarchy != g_blockHierarchyMaps.end()) {
                for (const auto& item : hierarchy->second)
                    g_activePackageHierarchyMap.emplace(item.first, item.second);
            }
            const auto locomotion = g_blockLocomotionMaps.find(blockName);
            if (locomotion != g_blockLocomotionMaps.end()) {
                for (const auto& item : locomotion->second)
                    g_activePackageLocomotionMap.emplace(item.first, item.second);
            }
        }
    }

    g_activeHierarchyMap = g_activePackageHierarchyMap.empty()
        ? nullptr : &g_activePackageHierarchyMap;
    g_activeLocomotionMap = g_activePackageLocomotionMap.empty()
        ? nullptr : &g_activePackageLocomotionMap;

    WritePluginLog(ANDROID_LOG_INFO, "INFO",
        "Skin package activated: model=%s, privateBlocks=%zu, mappedAnims=%zu, locomotionEntries=%zu.",
        modelName.c_str(), package == g_modelPrivateBlocks.end() ? 0u : package->second.size(),
        g_activePackageHierarchyMap.size(), g_activePackageLocomotionMap.size());
}

static size_t BuildAndActivateHierarchyMap(
    const std::string& blockName,
    void* customBlock,
    const std::vector<IFPAnimationInfo>& animations) {
    if (!customBlock || !g_getAnimBlock || !g_getAnimationByBlock) return 0;
    if (!g_vanillaPedBlock) {
        g_vanillaPedBlock = g_getAnimBlock("ped");
    }
    if (!g_vanillaPedBlock) {
        WritePluginLog(ANDROID_LOG_WARN, "WARN",
            "Hierarchy map skipped for %s: vanilla 'ped' block not found.", blockName.c_str());
        return 0;
    }

    auto& blockMap = g_blockHierarchyMaps[blockName];
    if (blockMap.empty()) {
        for (const auto& anim : animations) {
            const char* name = anim.name.c_str();
            if (!name || !*name) continue;
            void* vanillaHier = g_getAnimationByBlock(name, g_vanillaPedBlock);
            void* customHier = g_getAnimationByBlock(name, customBlock);
            if (vanillaHier && customHier && vanillaHier != customHier) {
                blockMap[vanillaHier] = customHier;
            }
        }
    }

    auto& locoMap = g_blockLocomotionMaps[blockName];
    if (locoMap.empty()) {
        auto findFirst = [&](std::initializer_list<const char*> candidates) -> void* {
            for (const char* name : candidates) {
                void* hier = g_getAnimationByBlock(name, customBlock);
                if (hier) return hier;
            }
            return nullptr;
        };
        if (void* h = findFirst({"WALK_player", "WALK_civi", "WOMAN_walknorm", "WOMAN_walkbusy"})) locoMap[0] = h;
        if (void* h = findFirst({"RUN_player", "RUN_civi", "WOMAN_run", "WOMAN_runbusy"})) locoMap[1] = h;
        if (void* h = findFirst({"sprint_civi", "sprint_panic", "SPRINT_civi", "SPRINT_panic", "WOMAN_runpanic", "RUN_player"})) locoMap[2] = h;
        if (void* h = findFirst({"IDLE_stance", "WOMAN_idlestance"})) locoMap[3] = h;
        if (void* h = findFirst({"WALK_start"})) locoMap[5] = h;
        WritePluginLog(ANDROID_LOG_INFO, "INFO",
            "Locomotion map built [%s]: walk=%p, run=%p, sprint=%p, idle=%p, walkStart=%p.",
            blockName.c_str(),
            locoMap.count(0) ? locoMap[0] : nullptr,
            locoMap.count(1) ? locoMap[1] : nullptr,
            locoMap.count(2) ? locoMap[2] : nullptr,
            locoMap.count(3) ? locoMap[3] : nullptr,
            locoMap.count(5) ? locoMap[5] : nullptr);
    }

    g_loggedReplacedCount = 0;
    g_loggedGroupBlendCount = 0;
    g_loggedGroupAddCount = 0;
    g_loggedGroupSyncCount = 0;
    for (int i = 0; i < 6; ++i) g_loggedGroupSwapPerId[i] = 0;
    g_loggedAssocLayoutProbe = false;
    return blockMap.size();
}

static void* HookedBlendAnimationHier(void* clump, void* hierarchy, int flags, float delta) {
    if (clump && clump == g_lastVerifiedPlayerClump &&
        g_activeCustomBlock && hierarchy && g_activeHierarchyMap && !g_activeHierarchyMap->empty()) {
        auto it = g_activeHierarchyMap->find(hierarchy);
        if (it != g_activeHierarchyMap->end() && it->second) {
            if (g_loggedReplacedCount < 16) {
                ++g_loggedReplacedCount;
                WritePluginLog(ANDROID_LOG_INFO, "INFO",
                    "Anim override [%s]: BlendAnimation(hier %p -> %p, flags=0x%x, delta=%.2f) [%u/16].",
                    g_activeCustomModel.c_str(), hierarchy, it->second, flags, delta, g_loggedReplacedCount);
            }
            hierarchy = it->second;
        }
    }
    return reinterpret_cast<BlendAnimationHierFn>(g_originalBlendAnimationHier)(clump, hierarchy, flags, delta);
}

// Zero-mutation safe locomotion override (v0.7.0):
// NEVER mutate CAnimBlendStaticAssociation in memory (Build #129/#130 proved that
// swapping only m_pHierarchy at +24 leaves m_pSequenceArray at +16 pointing to the
// vanilla array, causing an immediate freeze on walk/run/crouch).
// Instead:
// 1. Read vanilla m_nFlags / m_nAnimId / m_nAnimGroup READ-ONLY from GetAnimAssociation
//    so root-motion / movement flags (e.g. ASSOC_MOVEMENT) are preserved.
// 2. Call original BlendAnimation(clump, customHier, blendFlags, delta).
// 3. Only write m_nAnimGroup / m_nAnimId / m_nFlags onto the new CAnimBlendAssociation
//    when its runtime layout matches verified sentinels (m_pHierarchy == customHier).
static bool ReadStaticAssocFlags(int assocGroup, int animId, uint16_t* outFlags,
                                 uint16_t* rawW8, uint16_t* rawW10, uint16_t* rawW12, uint16_t* rawW14) {
    if (!g_getAnimAssociationById) return false;
    void* baseAssoc = g_getAnimAssociationById(assocGroup, animId);
    if (!baseAssoc) return false;
    const auto baseAddr = reinterpret_cast<uintptr_t>(baseAssoc);
    if (!IsStaticReadableRangeCached(baseAssoc, 32)) return false;

    const uint16_t w8  = *reinterpret_cast<const uint16_t*>(baseAddr + 8);
    const uint16_t w10 = *reinterpret_cast<const uint16_t*>(baseAddr + 10);
    const uint16_t w12 = *reinterpret_cast<const uint16_t*>(baseAddr + 12);
    const uint16_t w14 = *reinterpret_cast<const uint16_t*>(baseAddr + 14);
    if (rawW8)  *rawW8  = w8;
    if (rawW10) *rawW10 = w10;
    if (rawW12) *rawW12 = w12;
    if (rawW14) *rawW14 = w14;

    const int16_t tplAnimId = static_cast<int16_t>(w10);
    const int16_t tplAnimGroup = static_cast<int16_t>(w12);
    if (tplAnimId == animId && tplAnimGroup == assocGroup && outFlags) {
        *outFlags = w14;
        return true;
    }
    return false;
}

static bool TagCustomAssociation(void* assoc, void* customHier, int assocGroup, int animId,
                                 uint16_t tplFlags, bool tplVerified) {
    if (!assoc || !tplVerified) return false;
    const auto aAddr = reinterpret_cast<uintptr_t>(assoc);
    if (!IsSlotWritableCached(assoc, 72)) return false;

    void* hierAt40 = *reinterpret_cast<void* const*>(aAddr + 40);
    int16_t idAt68 = *reinterpret_cast<const int16_t*>(aAddr + 68);
    // Verified ARM64 GTA SA 2.10 layout (Build #132 log): +26=group, +40=hier, +68=animId, +70=flags.
    // Use bitwise OR on +70 so engine runtime bits (e.g. 0x1 ANIMATION_STARTED) are NEVER cleared.
    if (hierAt40 == customHier && idAt68 == -1) {
        *reinterpret_cast<int16_t*>(aAddr + 26) = static_cast<int16_t>(assocGroup);
        *reinterpret_cast<int16_t*>(aAddr + 68) = static_cast<int16_t>(animId);
        *reinterpret_cast<uint16_t*>(aAddr + 70) |= tplFlags;
        return true;
    }
    if (hierAt40 == customHier && idAt68 == animId) {
        *reinterpret_cast<uint16_t*>(aAddr + 70) |= tplFlags;
        return true;
    }
    if (!g_loggedAssocLayoutProbe) {
        g_loggedAssocLayoutProbe = true;
        WritePluginLog(ANDROID_LOG_INFO, "INFO",
            "Assoc layout probe [%s]: assoc=%p customHier=%p h@40=%p g@26=%d id@68=%d f@70=0x%x (tag skipped safely).",
            g_activeCustomModel.c_str(), assoc, customHier, hierAt40,
            static_cast<int>(*reinterpret_cast<const int16_t*>(aAddr + 26)),
            static_cast<int>(idAt68),
            static_cast<unsigned int>(*reinterpret_cast<const uint16_t*>(aAddr + 70)));
    }
    return false;
}

static void* TrySafeLocomotionRedirect(const char* hookName, void* clump, int assocGroup, int animId, float delta) {
    if (g_groupSwapDepth > 0) return nullptr;
    if (!clump || clump != g_lastVerifiedPlayerClump) return nullptr;
    if (!g_activeCustomBlock || !g_originalBlendAnimationHier) return nullptr;
    if (!g_uiMasterEnabled.load(std::memory_order_relaxed)) return nullptr;

    // Only redirect core looping locomotion in ped walk-style groups (54..68).
    // Weapon/combat/crouch/special groups intentionally stay on vanilla animations.
    if (animId < 0 || animId > 3) return nullptr;
    const bool enabled = (animId == 0 && g_uiWalkEnabled.load(std::memory_order_relaxed)) ||
        (animId == 1 && g_uiRunEnabled.load(std::memory_order_relaxed)) ||
        (animId == 2 && g_uiSprintEnabled.load(std::memory_order_relaxed)) ||
        (animId == 3 && g_uiIdleEnabled.load(std::memory_order_relaxed));
    if (!enabled) return nullptr;
    if (assocGroup < 54 || assocGroup > 68) return nullptr;

    if (!g_activeLocomotionMap) return nullptr;
    auto lit = g_activeLocomotionMap->find(animId);
    if (lit == g_activeLocomotionMap->end() || !lit->second) return nullptr;

    uint16_t tplFlags = 0x2;
    uint16_t w8 = 0, w10 = 0, w12 = 0, w14 = 0;
    const bool tplVerified = ReadStaticAssocFlags(assocGroup, animId, &tplFlags, &w8, &w10, &w12, &w14);
    // Preserve vanilla flags (including movement/root-motion & loop flags).
    const int blendFlags = tplVerified ? static_cast<int>(tplFlags) : 0x2;

    ++g_groupSwapDepth;
    void* assoc = reinterpret_cast<BlendAnimationHierFn>(g_originalBlendAnimationHier)(
        clump, lit->second, blendFlags, delta > 0.0f ? delta : 4.0f);
    --g_groupSwapDepth;

    const bool assocTagged = TagCustomAssociation(assoc, lit->second, assocGroup, animId, tplFlags, tplVerified);

    if (animId >= 0 && animId < 6 && g_loggedGroupSwapPerId[animId] < 4) {
        ++g_loggedGroupSwapPerId[animId];
        WritePluginLog(ANDROID_LOG_INFO, "INFO",
            "Loco redirect [%s]: %s(group=%d, animId=%d, delta=%.2f) tplOk=%d flags=0x%x raw=[%u,%u,%u,0x%x] tagged=%d -> hier=%p assoc=%p [%u/4].",
            g_activeCustomModel.c_str(), hookName, assocGroup, animId, delta,
            tplVerified ? 1 : 0, static_cast<unsigned int>(blendFlags),
            static_cast<unsigned int>(w8), static_cast<unsigned int>(w10),
            static_cast<unsigned int>(w12), static_cast<unsigned int>(w14),
            assocTagged ? 1 : 0, lit->second, assoc, g_loggedGroupSwapPerId[animId]);
    }
    return assoc;
}

static void* TrySafeLocomotionAddRedirect(void* clump, int assocGroup, int animId) {
    if (g_groupSwapDepth > 0) return nullptr;
    if (!clump || clump != g_lastVerifiedPlayerClump) return nullptr;
    if (!g_activeCustomBlock || !g_addAnimationHier) return nullptr;

    // Only redirect core looping locomotion in ped walk-style groups (54..68).
    // Call CAnimManager::AddAnimation(clump, customHier, flags) — NOT BlendAnimation() —
    // so sibling move/weapon associations are never blended out or clobbered.
    if (animId < 0 || animId > 3) return nullptr;
    const bool enabled = (animId == 0 && g_uiWalkEnabled.load(std::memory_order_relaxed)) ||
        (animId == 1 && g_uiRunEnabled.load(std::memory_order_relaxed)) ||
        (animId == 2 && g_uiSprintEnabled.load(std::memory_order_relaxed)) ||
        (animId == 3 && g_uiIdleEnabled.load(std::memory_order_relaxed));
    if (!enabled || !g_uiMasterEnabled.load(std::memory_order_relaxed)) return nullptr;
    if (assocGroup < 54 || assocGroup > 68) return nullptr;

    if (!g_activeLocomotionMap) return nullptr;
    auto lit = g_activeLocomotionMap->find(animId);
    if (lit == g_activeLocomotionMap->end() || !lit->second) return nullptr;

    uint16_t tplFlags = 0x2;
    uint16_t w8 = 0, w10 = 0, w12 = 0, w14 = 0;
    const bool tplVerified = ReadStaticAssocFlags(assocGroup, animId, &tplFlags, &w8, &w10, &w12, &w14);
    const int addFlags = tplVerified ? static_cast<int>(tplFlags) : 0x2;

    ++g_groupSwapDepth;
    void* assoc = g_addAnimationHier(clump, lit->second, addFlags);
    --g_groupSwapDepth;

    const bool assocTagged = TagCustomAssociation(assoc, lit->second, assocGroup, animId, tplFlags, tplVerified);

    if (animId >= 0 && animId < 6 && g_loggedGroupSwapPerId[animId] < 4) {
        ++g_loggedGroupSwapPerId[animId];
        WritePluginLog(ANDROID_LOG_INFO, "INFO",
            "Loco add-redirect [%s]: AddAnimation(group=%d, animId=%d) tplOk=%d flags=0x%x raw=[%u,%u,%u,0x%x] tagged=%d -> hier=%p assoc=%p [%u/4].",
            g_activeCustomModel.c_str(), assocGroup, animId,
            tplVerified ? 1 : 0, static_cast<unsigned int>(addFlags),
            static_cast<unsigned int>(w8), static_cast<unsigned int>(w10),
            static_cast<unsigned int>(w12), static_cast<unsigned int>(w14),
            assocTagged ? 1 : 0, lit->second, assoc, g_loggedGroupSwapPerId[animId]);
    }
    return assoc;
}

static void* HookedBlendAnimationGroup(void* clump, int assocGroup, int animId, float delta) {
    if (clump && clump == g_lastVerifiedPlayerClump && g_activeCustomBlock && g_loggedGroupBlendCount < 8) {
        ++g_loggedGroupBlendCount;
        WritePluginLog(ANDROID_LOG_INFO, "INFO",
            "Group observe [%s]: BlendAnimation(group=%d, animId=%d, delta=%.2f) [%u/8].",
            g_activeCustomModel.c_str(), assocGroup, animId, delta, g_loggedGroupBlendCount);
    }
    if (void* assoc = TrySafeLocomotionRedirect("BlendAnimation", clump, assocGroup, animId, delta)) {
        return assoc;
    }
    return reinterpret_cast<BlendAnimationGroupFn>(g_originalBlendAnimationGroup)(clump, assocGroup, animId, delta);
}

static void* HookedAddAnimationGroup(void* clump, int assocGroup, int animId) {
    if (clump && clump == g_lastVerifiedPlayerClump && g_activeCustomBlock && g_loggedGroupAddCount < 8) {
        ++g_loggedGroupAddCount;
        WritePluginLog(ANDROID_LOG_INFO, "INFO",
            "Group observe [%s]: AddAnimation(group=%d, animId=%d) [%u/8].",
            g_activeCustomModel.c_str(), assocGroup, animId, g_loggedGroupAddCount);
    }
    if (void* assoc = TrySafeLocomotionAddRedirect(clump, assocGroup, animId)) {
        return assoc;
    }
    return reinterpret_cast<AddAnimationGroupFn>(g_originalAddAnimationGroup)(clump, assocGroup, animId);
}

static void* HookedAddAnimationAndSyncGroup(void* clump, void* assocToSync, int assocGroup, int animId) {
    if (clump && clump == g_lastVerifiedPlayerClump && g_activeCustomBlock && g_loggedGroupSyncCount < 8) {
        ++g_loggedGroupSyncCount;
        WritePluginLog(ANDROID_LOG_INFO, "INFO",
            "Group observe [%s]: AddAnimationAndSync(group=%d, animId=%d) [%u/8].",
            g_activeCustomModel.c_str(), assocGroup, animId, g_loggedGroupSyncCount);
    }
    // Keep AddAnimationAndSync vanilla so synced move/weapon blends never collide.
    return reinterpret_cast<AddAnimationAndSyncGroupFn>(g_originalAddAnimationAndSyncGroup)(clump, assocToSync, assocGroup, animId);
}

static bool IsPrivateBlockLoaded(const std::string& blockName) {
    for (const auto& name : g_loadedPrivateBlocks) {
        if (name == blockName) return true;
    }
    return false;
}

static void CancelPendingUnload(const std::string& blockName) {
    for (auto it = g_pendingUnloads.begin(); it != g_pendingUnloads.end(); ) {
        if (it->blockName == blockName) {
            WritePluginLog(ANDROID_LOG_INFO, "INFO",
                "Auto-unload cancelled for %s (%s): player switched back before delay expired.",
                it->modelName.c_str(), it->blockName.c_str());
            it = g_pendingUnloads.erase(it);
        } else {
            ++it;
        }
    }
}

static void ScheduleBlockUnload(const std::string& blockName, const std::string& modelName, int blockIndex) {
    if (blockName.empty() || blockName == "ped" || blockName == "PED") return;

    // CAnimBlendAssociation objects can outlive a player-model transition and
    // retain pointers into a private IFP's hierarchy pool. A frame-count delay
    // is not proof that those associations have been destroyed. Keep the block
    // resident for this process; the pool-capacity preflight prevents unsafe
    // additional loads. This deliberately favors memory safety over reclamation.
    WritePluginLog(ANDROID_LOG_WARN, "WARN",
        "Auto-unload suppressed for %s (block=%s, index=%d): live animation-association lifetime is not verifiable; retaining block memory.",
        modelName.c_str(), blockName.c_str(), blockIndex);
}

static void DeactivateActiveCustomBlock(const char* reason, const char* nextModel) {
    if (!g_activeCustomBlock && !g_activeHierarchyMap && !g_activeLocomotionMap) return;

    const std::string oldModel = g_activeCustomModel;
    const std::string oldBlock = g_activeCustomBlockName;
    const int oldIndex = g_activeCustomBlockIndex;
    const size_t mapped = g_activeHierarchyMap ? g_activeHierarchyMap->size() : 0u;

    if (!oldBlock.empty())
        ScheduleBlockUnload(oldBlock, oldModel, oldIndex);

    g_activeCustomBlock = nullptr;
    g_activeCustomBlockIndex = -1;
    g_activeCustomBlockName.clear();
    g_activeCustomModel.clear();
    g_activePackageHierarchyMap.clear();
    g_activePackageLocomotionMap.clear();
    g_activeHierarchyMap = nullptr;
    g_activeLocomotionMap = nullptr;

    WritePluginLog(ANDROID_LOG_INFO, "INFO",
        "Detached previous custom IFP before %s: model=%s, block=%s, mappedAnims=%zu; cached hierarchy data remains resident.",
        reason ? reason : "model transition",
        oldModel.c_str(), oldBlock.c_str(), mapped);
    (void)nextModel;
}

static void EraseLoadedBlockRecord(const std::string& blockName) {
    for (auto it = g_loadedPrivateBlocks.begin(); it != g_loadedPrivateBlocks.end(); ) {
        if (*it == blockName) it = g_loadedPrivateBlocks.erase(it);
        else ++it;
    }
    g_blockHierarchyMaps.erase(blockName);
    g_blockLocomotionMaps.erase(blockName);
}

static void ExecuteBlockUnloadNow(const PendingBlockUnload& entry) {
    if (entry.blockName.empty() || entry.blockName == "ped" || entry.blockName == "PED") return;
    if (entry.blockName == g_activeCustomBlockName) return;
    if (!g_removeAnimBlockRef || !g_removeAnimBlock || !g_getAnimBlockIndex) return;

    const int liveIndex = g_getAnimBlockIndex(entry.blockName.c_str());
    if (liveIndex < 0) {
        EraseLoadedBlockRecord(entry.blockName);
        return;
    }

    int32_t blocksBefore = -1, animsBefore = -1;
    if (g_numAnimBlocksAddress && g_numAnimBlocksSymbolSize == sizeof(int32_t))
        (void)SafeReadMemory(&blocksBefore, reinterpret_cast<const void*>(g_numAnimBlocksAddress), sizeof(blocksBefore));
    if (g_numAnimationsAddress && g_numAnimationsSymbolSize == sizeof(int32_t))
        (void)SafeReadMemory(&animsBefore, reinterpret_cast<const void*>(g_numAnimationsAddress), sizeof(animsBefore));

    auto logBlockBytes = [&](const char* phase) {
        if (!g_getAnimBlock) return;
        void* blkPtr = g_getAnimBlock(entry.blockName.c_str());
        if (!blkPtr) return;
        uint8_t raw[32] = {};
        if (!SafeReadMemory(raw, blkPtr, sizeof(raw))) return;
        char hex[32 * 3 + 1] = {};
        for (size_t i = 0; i < sizeof(raw); ++i) {
            snprintf(hex + i * 3, sizeof(hex) - i * 3, "%02X%s", raw[i], i + 1 == sizeof(raw) ? "" : " ");
        }
        WritePluginLog(ANDROID_LOG_INFO, "INFO",
            "AnimBlock probe [%s %s]: ptr=%p bytes=%s",
            entry.blockName.c_str(), phase, blkPtr, hex);
    };

    logBlockBytes("before_unload");
    g_removeAnimBlockRef(liveIndex);
    g_removeAnimBlock(liveIndex);
    logBlockBytes("after_unload");
    EraseLoadedBlockRecord(entry.blockName);
    g_unloadedPrivateBlocks.insert(entry.blockName);

    int32_t blocksAfter = -1, animsAfter = -1;
    if (g_numAnimBlocksAddress && g_numAnimBlocksSymbolSize == sizeof(int32_t))
        (void)SafeReadMemory(&blocksAfter, reinterpret_cast<const void*>(g_numAnimBlocksAddress), sizeof(blocksAfter));
    if (g_numAnimationsAddress && g_numAnimationsSymbolSize == sizeof(int32_t))
        (void)SafeReadMemory(&animsAfter, reinterpret_cast<const void*>(g_numAnimationsAddress), sizeof(animsAfter));

    WritePluginLog(ANDROID_LOG_INFO, "INFO",
        "Auto-unload SUCCESS: model=%s, block=%s, index=%d (blocks=%d->%d/%d, anims=%d->%d/%d).",
        entry.modelName.c_str(), entry.blockName.c_str(), liveIndex,
        blocksBefore, blocksAfter, kMaxAnimBlocks,
        animsBefore, animsAfter, kMaxAnimHierarchies);
}

static void ProcessPendingUnloads(bool forceAll) {
    if (g_pendingUnloads.empty()) return;
    std::vector<PendingBlockUnload> ready;
    for (auto it = g_pendingUnloads.begin(); it != g_pendingUnloads.end(); ) {
        if (it->blockName == g_activeCustomBlockName) {
            it = g_pendingUnloads.erase(it);
            continue;
        }
        if (forceAll || it->remainingFrames == 0) {
            ready.push_back(*it);
            it = g_pendingUnloads.erase(it);
        } else {
            --it->remainingFrames;
            ++it;
        }
    }
    for (const auto& entry : ready) {
        ExecuteBlockUnloadNow(entry);
    }
}

static bool ReadFileBytesBounded(const std::string& path, std::vector<uint8_t>& out, size_t maxBytes, std::string* error) {
    out.clear();
    FILE* file = fopen(path.c_str(), "rb");
    if (!file) {
        if (error) *error = "cannot open file";
        return false;
    }
    if (fseek(file, 0, SEEK_END) != 0) {
        fclose(file);
        if (error) *error = "seek end failed";
        return false;
    }
    const long fileSize = ftell(file);
    if (fileSize <= 0 || static_cast<size_t>(fileSize) > maxBytes) {
        fclose(file);
        if (error) *error = "invalid or oversized file";
        return false;
    }
    if (fseek(file, 0, SEEK_SET) != 0) {
        fclose(file);
        if (error) *error = "seek start failed";
        return false;
    }
    out.resize(static_cast<size_t>(fileSize));
    const size_t readBytes = fread(out.data(), 1, out.size(), file);
    fclose(file);
    if (readBytes != out.size()) {
        out.clear();
        if (error) *error = "short read";
        return false;
    }
    return true;
}

static void TryLoadPrivateIFP(
    const std::string& modelName,
    const std::string& blockName,
    const std::string& preparedPath,
    uint32_t requiredHierarchies,
    const std::vector<IFPAnimationInfo>& animations) {
    if (blockName == "ped" || blockName == "PED" || blockName.empty()) {
        WritePluginLog(ANDROID_LOG_WARN, "WARN", "Safe loader aborted: invalid/colliding block name '%s'.", blockName.c_str());
        return;
    }
    if (g_activeCustomBlock && !g_activeCustomModel.empty() &&
        NormalizeModelKey(g_activeCustomModel) != NormalizeModelKey(modelName)) {
        DeactivateActiveCustomBlock("loading a different skin package", modelName.c_str());
    }
    if (IsPrivateBlockLoaded(blockName)) {
        CancelPendingUnload(blockName);
        const int existingIdx = g_getAnimBlockIndex ? g_getAnimBlockIndex(blockName.c_str()) : -1;
        void* existingBlk = g_getAnimBlock ? g_getAnimBlock(blockName.c_str()) : nullptr;
        g_activeCustomBlock = existingBlk;
        g_activeCustomBlockIndex = existingIdx;
        g_activeCustomBlockName = blockName;
        g_activeCustomModel = modelName;
        const size_t mappedCount = BuildAndActivateHierarchyMap(blockName, existingBlk, animations);
        RegisterModelPrivateBlock(modelName, blockName);
        ActivateModelPrivatePackage(modelName);
        WritePluginLog(ANDROID_LOG_INFO, "INFO",
            "Safe loader: reactivated cached private block %s (index=%d, mappedAnims=%zu) for %s.",
            blockName.c_str(), existingIdx, mappedCount, modelName.c_str());
        if (existingBlk && g_blendAnimationHier && g_lastVerifiedPlayerClump && g_getAnimationByBlock) {
            void* idleHier = g_getAnimationByBlock("IDLE_stance", existingBlk);
            if (idleHier) {
                void* assoc = g_blendAnimationHier(g_lastVerifiedPlayerClump, idleHier, 0x2, 8.0f);
                WritePluginLog(ANDROID_LOG_INFO, "INFO",
                    "Playback test [cached %s]: BlendAnimation(IDLE_stance) -> assoc=%p.", blockName.c_str(), assoc);
            }
        }
        return;
    }
    if (!g_rwStreamOpen || !g_rwStreamClose || !g_loadAnimFile ||
        !g_getAnimBlock || !g_getAnimBlockIndex || !g_getAnimationByBlock ||
        !g_addAnimBlockRef || !g_imGonnaUseStreamingMemory || !g_haveUsedStreamingMemory) {
        WritePluginLog(ANDROID_LOG_WARN, "WARN", "Safe loader skipped for %s: one or more required native symbols are missing.", modelName.c_str());
        return;
    }
    if (!g_numAnimationsAddress || !g_numAnimBlocksAddress ||
        g_numAnimationsSymbolSize != sizeof(int32_t) ||
        g_numAnimBlocksSymbolSize != sizeof(int32_t)) {
        WritePluginLog(ANDROID_LOG_WARN, "WARN", "Safe loader skipped for %s: pool counter symbols are unavailable.", modelName.c_str());
        return;
    }

    int32_t blocksBefore = -1;
    int32_t animsBefore = -1;
    if (!SafeReadMemory(&blocksBefore, reinterpret_cast<const void*>(g_numAnimBlocksAddress), sizeof(blocksBefore)) ||
        !SafeReadMemory(&animsBefore, reinterpret_cast<const void*>(g_numAnimationsAddress), sizeof(animsBefore))) {
        WritePluginLog(ANDROID_LOG_WARN, "WARN", "Safe loader skipped for %s: cannot safely read pool counters.", modelName.c_str());
        return;
    }

    const int existingIndex = g_getAnimBlockIndex(blockName.c_str());
    const bool reloadingUnloadedSlot = (existingIndex >= 0 && g_unloadedPrivateBlocks.count(blockName) > 0);
    if (existingIndex >= 0 && !reloadingUnloadedSlot) {
        WritePluginLog(ANDROID_LOG_WARN, "WARN", "Safe loader aborted: block %s already exists at index %d.", blockName.c_str(), existingIndex);
        return;
    }

    if (reloadingUnloadedSlot) {
        WritePluginLog(ANDROID_LOG_INFO, "INFO",
            "Reloading previously unloaded private block %s into existing slot index=%d (before: blocks=%d, anims=%d).",
            blockName.c_str(), existingIndex, blocksBefore, animsBefore);
    } else {
        std::string budgetReason;
        if (!CanFitPrivateIFP(blocksBefore, animsBefore, requiredHierarchies, &budgetReason)) {
            if (!g_pendingUnloads.empty()) {
                WritePluginLog(ANDROID_LOG_INFO, "INFO",
                    "Pool tight before loading %s; flushing %zu pending auto-unload(s) first.",
                    modelName.c_str(), g_pendingUnloads.size());
                ProcessPendingUnloads(true);
                (void)SafeReadMemory(&blocksBefore, reinterpret_cast<const void*>(g_numAnimBlocksAddress), sizeof(blocksBefore));
                (void)SafeReadMemory(&animsBefore, reinterpret_cast<const void*>(g_numAnimationsAddress), sizeof(animsBefore));
                budgetReason.clear();
            }
            if (!CanFitPrivateIFP(blocksBefore, animsBefore, requiredHierarchies, &budgetReason)) {
                WritePluginLog(ANDROID_LOG_WARN, "WARN", "Safe loader blocked for %s: %s.", modelName.c_str(), budgetReason.c_str());
                return;
            }
        }
    }

    std::vector<uint8_t> payload;
    std::string readError;
    if (!ReadFileBytesBounded(preparedPath, payload, kMaxPrivateIfpBytes, &readError)) {
        WritePluginLog(ANDROID_LOG_WARN, "WARN", "Safe loader failed to read %s: %s.", preparedPath.c_str(), readError.c_str());
        return;
    }

    // The original IFP under Animations/ is always preserved. The optional
    // cleanup setting only controls the verified temporary copy in Prepared/.
    if (g_uiState.autoDeletePreparedAfterLoad) {
        if (unlink(preparedPath.c_str()) == 0) {
            WritePluginLog(ANDROID_LOG_INFO, "INFO",
                "Auto-cleanup: removed temporary prepared IFP %s after reading %zu bytes; original animation file was preserved.",
                preparedPath.c_str(), payload.size());
        } else if (errno != ENOENT) {
            WritePluginLog(ANDROID_LOG_WARN, "WARN",
                "Auto-cleanup could not remove temporary prepared IFP %s (errno=%d); original animation file was preserved.",
                preparedPath.c_str(), errno);
        }
    } else {
        WritePluginLog(ANDROID_LOG_INFO, "INFO",
            "Auto-cleanup disabled; keeping verified prepared IFP %s. Original animation file was preserved.",
            preparedPath.c_str());
    }

    RwMemory memInfo {};
    memInfo.start = payload.data();
    memInfo.length = static_cast<uint32_t>(payload.size());
    void* stream = g_rwStreamOpen(kRwStreamMemory, kRwStreamRead, &memInfo);
    if (!stream) {
        WritePluginLog(ANDROID_LOG_ERROR, "ERROR", "Safe loader failed: RwStreamOpen returned null for %s (%zu bytes).", blockName.c_str(), payload.size());
        return;
    }

    WritePluginLog(ANDROID_LOG_INFO, "INFO",
        "Safe loader calling LoadAnimFile for model=%s, block=%s, bytes=%zu (before: blocks=%d, anims=%d).",
        modelName.c_str(), blockName.c_str(), payload.size(), blocksBefore, animsBefore);

    g_imGonnaUseStreamingMemory();
    g_loadAnimFile(stream, true, nullptr);
    g_haveUsedStreamingMemory();
    g_rwStreamClose(stream, &memInfo);

    int32_t blocksAfter = -1;
    int32_t animsAfter = -1;
    (void)SafeReadMemory(&blocksAfter, reinterpret_cast<const void*>(g_numAnimBlocksAddress), sizeof(blocksAfter));
    (void)SafeReadMemory(&animsAfter, reinterpret_cast<const void*>(g_numAnimationsAddress), sizeof(animsAfter));

    const int loadedIndex = g_getAnimBlockIndex(blockName.c_str());
    void* loadedBlock = g_getAnimBlock(blockName.c_str());
    if (loadedIndex < 0 || !loadedBlock) {
        WritePluginLog(ANDROID_LOG_ERROR, "ERROR",
            "Safe loader finished but block %s was not found (index=%d, block=%p, after: blocks=%d, anims=%d).",
            blockName.c_str(), loadedIndex, loadedBlock, blocksAfter, animsAfter);
        return;
    }

    g_addAnimBlockRef(loadedIndex);
    g_unloadedPrivateBlocks.erase(blockName);
    g_loadedPrivateBlocks.push_back(blockName);
    RegisterModelPrivateBlock(modelName, blockName);
    g_activeCustomBlock = loadedBlock;
    g_activeCustomBlockIndex = loadedIndex;
    g_activeCustomBlockName = blockName;
    g_activeCustomModel = modelName;
    const size_t mappedCount = BuildAndActivateHierarchyMap(blockName, loadedBlock, animations);
    ActivateModelPrivatePackage(modelName);
    WritePluginLog(ANDROID_LOG_INFO, "INFO",
        "Safe loader SUCCESS: model=%s, block=%s, index=%d, blockPtr=%p, mappedAnims=%zu (after: blocks=%d/%d, anims=%d/%d).",
        modelName.c_str(), blockName.c_str(), loadedIndex, loadedBlock, mappedCount,
        blocksAfter, kMaxAnimBlocks, animsAfter, kMaxAnimHierarchies);

    const char* probeNames[] = { "WALK_player", "RUN_player", "IDLE_stance", "abseil" };
    for (const char* animName : probeNames) {
        void* hier = g_getAnimationByBlock(animName, loadedBlock);
        WritePluginLog(ANDROID_LOG_INFO, "INFO", "Hierarchy probe [%s]: %s=%p.", blockName.c_str(), animName, hier);
    }
    const size_t sampleCount = animations.size() < 3 ? animations.size() : 3;
    for (size_t i = 0; i < sampleCount; ++i) {
        const char* animName = animations[i].name.c_str();
        void* hier = g_getAnimationByBlock(animName, loadedBlock);
        WritePluginLog(ANDROID_LOG_INFO, "INFO", "IFP sample hierarchy [%s]: %s=%p.", blockName.c_str(), animName, hier);
    }

    if (g_blendAnimationHier && g_lastVerifiedPlayerClump) {
        void* idleHier = g_getAnimationByBlock("IDLE_stance", loadedBlock);
        if (idleHier) {
            void* assoc = g_blendAnimationHier(g_lastVerifiedPlayerClump, idleHier, 0x2, 8.0f);
            WritePluginLog(ANDROID_LOG_INFO, "INFO",
                "Playback test [%s]: BlendAnimation(clump=%p, IDLE_stance=%p, flags=0x2, delta=8.0) -> assoc=%p.",
                blockName.c_str(), g_lastVerifiedPlayerClump, idleHier, assoc);
        } else {
            WritePluginLog(ANDROID_LOG_WARN, "WARN",
                "Playback test skipped for %s: IDLE_stance hierarchy not found.", blockName.c_str());
        }
    } else {
        WritePluginLog(ANDROID_LOG_WARN, "WARN",
            "Playback test skipped for %s: BlendAnimation=%p, clump=%p.",
            blockName.c_str(), reinterpret_cast<void*>(g_blendAnimationHier), g_lastVerifiedPlayerClump);
    }
}

static bool PrepareIsolatedIFPCopy(const std::string& modelName, const std::string& sourcePath, std::string* outBlockName, std::string* outPath) {
    if (!aml) return false;
    const char* androidFiles = aml->GetAndroidDataPath();
    if (!androidFiles || !*androidFiles) {
        WritePluginLog(ANDROID_LOG_WARN, "WARN", "Private IFP preparation skipped: Android files path is unavailable.");
        return false;
    }
    const std::string directory = std::string(androidFiles) + "/DamzMods/SkinAnimation/Prepared";
    if (!aml->CreateDirRecursive(directory.c_str())) {
        WritePluginLog(ANDROID_LOG_WARN, "WARN", "Private IFP preparation skipped: cannot create %s.", directory.c_str());
        return false;
    }
    const std::string blockName = MakePrivateBlockName(modelName, sourcePath);
    const std::string outputPath = directory + "/" + blockName + ".ifp";
    std::string error;
    if (!RewriteANP23BlockName(sourcePath, outputPath, blockName, &error)) {
        WritePluginLog(ANDROID_LOG_WARN, "WARN", "Private IFP copy preparation failed for %s (%s): %s; source file was preserved.", modelName.c_str(), blockName.c_str(), error.c_str());
        return false;
    }
    IFPMetadata prepared;
    if (!InspectIFPHeader(outputPath, prepared, &error) || prepared.blockName != blockName) {
        WritePluginLog(ANDROID_LOG_ERROR, "ERROR", "Private IFP copy verification failed for %s: %s.", modelName.c_str(), error.c_str());
        return false;
    }
    WritePluginLog(ANDROID_LOG_INFO, "INFO", "Private IFP copy prepared and verified: model=%s, privateBlock=%s, path=%s.", modelName.c_str(), blockName.c_str(), outputPath.c_str());
    if (outBlockName) *outBlockName = blockName;
    if (outPath) *outPath = outputPath;
    return true;
}
static void InspectMatchedIFP(const std::string& modelName, const std::string& path) {
    IFPMetadata metadata;
    std::string error;
    if (!InspectIFPHeader(path, metadata, &error)) {
        WritePluginLog(ANDROID_LOG_WARN, "WARN", "Matched %s.ifp failed safe header inspection: %s; native loading remains blocked.", modelName.c_str(), error.c_str());
        return;
    }
    WritePluginLog(ANDROID_LOG_INFO, "INFO", "IFP preflight: model=%s, format=%s, internalBlock=%s, declaredAnimations=%u, path=%s.", modelName.c_str(), metadata.format.c_str(), metadata.blockName.c_str(), metadata.animationCount, path.c_str());
    if (metadata.blockName == "ped" || metadata.blockName == "PED") {
        WritePluginLog(ANDROID_LOG_WARN, "WARN", "IFP preflight blocked: internal block %s is shared with the game pedestrian animations; loading unchanged could collide with vanilla ped data.", metadata.blockName.c_str());
    }
    if (metadata.format == "ANP3") {
        std::vector<IFPAnimationInfo> animations;
        uint32_t trailingBytes = 0;
        if (!InspectANP3Animations(path, animations, &trailingBytes, &error)) {
            WritePluginLog(ANDROID_LOG_WARN, "WARN", "ANP3 structural preflight failed for %s.ifp: %s; native loading remains blocked.", modelName.c_str(), error.c_str());
            return;
        }
        size_t totalNodes = 0, totalKeys = 0;
        for (const auto& animation : animations) { totalNodes += animation.nodes.size(); totalKeys += animation.keyframeCount; }
        WritePluginLog(ANDROID_LOG_INFO, "INFO", "ANP3 preflight passed: %lu animation records, %lu nodes, %lu keyframes, %u trailing bytes.", static_cast<unsigned long>(animations.size()), static_cast<unsigned long>(totalNodes), static_cast<unsigned long>(totalKeys), trailingBytes);
        const size_t sampleCount = animations.size() < 8 ? animations.size() : 8;
        for (size_t i = 0; i < sampleCount; ++i) WritePluginLog(ANDROID_LOG_INFO, "INFO", "IFP inventory [%lu]: animation=%s, nodes=%u, keys=%u.", static_cast<unsigned long>(i), animations[i].name.c_str(), animations[i].nodeCount, animations[i].keyframeCount);
        LogAnimationPoolCapacity(static_cast<uint32_t>(animations.size()), modelName);
        std::string privateBlockName;
        std::string preparedPath;
        if (PrepareIsolatedIFPCopy(modelName, path, &privateBlockName, &preparedPath)) {
            TryLoadPrivateIFP(modelName, privateBlockName, preparedPath,
                              static_cast<uint32_t>(animations.size()), animations);
        }
    } else {
        WritePluginLog(ANDROID_LOG_INFO, "INFO", "IFP preflight: detailed animation inventory is currently enabled only for ANP3; native loading remains blocked.");
    }
    WritePluginLog(ANDROID_LOG_INFO, "INFO", "IFP preflight complete for %s; if native loading was attempted, see the Safe loader result above for pool and association effects.", modelName.c_str());
}
static void ProbePlayerClump(void* candidateRwObject) {
    if (!candidateRwObject || !IsReadableRange(candidateRwObject, sizeof(uint32_t))) {
        WritePluginLog(ANDROID_LOG_WARN, "WARN", "Player clump probe skipped: candidate RenderWare object is not mapped.");
        return;
    }

    // RpClump begins with RwObject; its first byte is the RenderWare object type.
    // rpCLUMP is 2 in the matching Android 2.10 SDK. Do not call game functions
    // or follow plugin pointers unless the candidate passes this basic check.
    uint8_t rwType = 0xFF;
    if (!SafeReadMemory(&rwType, candidateRwObject, sizeof(rwType))) return;
    if (rwType != 2) {
        WritePluginLog(ANDROID_LOG_INFO, "INFO", "Player RenderWare object type=%u (expected rpCLUMP=2); clump plugin probe skipped.", rwType);
        return;
    }

    if (!g_clumpOffsetAddress || g_clumpOffsetSymbolSize != sizeof(int32_t)) {
        WritePluginLog(ANDROID_LOG_WARN, "WARN", "Player object is rpCLUMP, but ClumpOffset is unavailable or not an exact 4-byte symbol; plugin-data probe skipped.");
        return;
    }

    int32_t clumpOffset = -1;
    if (!SafeReadMemory(&clumpOffset, reinterpret_cast<const void*>(g_clumpOffsetAddress), sizeof(clumpOffset)) ||
        clumpOffset < 0 || clumpOffset > 0x100000) {
        WritePluginLog(ANDROID_LOG_WARN, "WARN", "Player object is rpCLUMP, but ClumpOffset value is unreadable or outside the conservative range; plugin-data probe skipped.");
        return;
    }

    const uintptr_t clumpAddress = reinterpret_cast<uintptr_t>(candidateRwObject);
    if (clumpAddress > UINTPTR_MAX - static_cast<uintptr_t>(clumpOffset) - sizeof(void*)) return;
    void* blendData = nullptr;
    const void* pluginSlot = reinterpret_cast<const void*>(clumpAddress + static_cast<uintptr_t>(clumpOffset));
    if (!SafeReadMemory(&blendData, pluginSlot, sizeof(blendData)) || !blendData) {
        WritePluginLog(ANDROID_LOG_INFO, "INFO", "rpCLUMP verified; ClumpOffset=%d, animation-plugin data pointer is null or unreadable.", clumpOffset);
        return;
    }

    // ListLink is two pointers on ARM64 (16 bytes); m_numBones follows it.
    // This remains a bounded, read-only ABI probe; no animation function is called.
    int32_t numBones = -1;
    const uintptr_t dataAddress = reinterpret_cast<uintptr_t>(blendData);
    if (dataAddress > UINTPTR_MAX - 16u ||
        !SafeReadMemory(&numBones, reinterpret_cast<const void*>(dataAddress + 16u), sizeof(numBones))) {
        WritePluginLog(ANDROID_LOG_WARN, "WARN", "rpCLUMP animation-plugin data pointer=%p is mapped, but bone-count field is unreadable.", blendData);
        return;
    }

    void* frameArrayPtr = nullptr;
    bool frameArrayRead = false;
    bool frameArrayMapped = false;
    if (dataAddress <= UINTPTR_MAX - 24u - sizeof(void*)) {
        frameArrayRead = SafeReadMemory(
            &frameArrayPtr,
            reinterpret_cast<const void*>(dataAddress + 24u),
            sizeof(frameArrayPtr));
        frameArrayMapped = frameArrayRead && frameArrayPtr &&
            IsReadableRange(frameArrayPtr, sizeof(uintptr_t));
    }

    const bool plausible = (numBones > 0 && numBones <= 256);
    if (plausible) {
        g_lastVerifiedPlayerClump = candidateRwObject;
    }
    WritePluginLog(ANDROID_LOG_INFO, "INFO",
        "Player clump ABI probe: type=rpCLUMP, ClumpOffset=%d, pluginData=%p, numBones=%d, framesPtr=%p, framesMapped=%d, plausible=%d.",
        clumpOffset, blendData, numBones, frameArrayPtr, frameArrayMapped ? 1 : 0,
        plausible ? 1 : 0);
}

static void ObservePlayerModel(void* player) {
    if (!player || !g_modelInfoTable || g_modelInfoTableSize < 20000u * sizeof(uintptr_t))
        return;

    // Candidate offsets are derived from the matching GTA SA Android 2.10 ARM64
    // source: CEntity::m_nModelIndex at byte offset 50; CBaseModelInfo::m_modelName
    // at byte offset 12. Every memory read is range-checked against /proc/self/maps.
    const uintptr_t playerAddress = reinterpret_cast<uintptr_t>(player);
    const void* modelIndexAddress = reinterpret_cast<const void*>(playerAddress + 50u);
    int16_t modelIndex = -1;
    if (!SafeReadMemory(&modelIndex, modelIndexAddress, sizeof(modelIndex))) {
        if (!g_loggedModelReadFailure) {
            WritePluginLog(ANDROID_LOG_WARN, "WARN", "Could not safely read candidate player model-index field at offset 50; model detection is paused.");
            g_loggedModelReadFailure = true;
        }
        return;
    }

    if (modelIndex < 0 || modelIndex >= 20000) {
        if (!g_loggedModelReadFailure) {
            WritePluginLog(ANDROID_LOG_WARN, "WARN", "Player model-index candidate is outside valid range: %d; model detection is paused.", modelIndex);
            g_loggedModelReadFailure = true;
        }
        return;
    }

    // Refresh the live player RpClump pointer even when modelIndex is unchanged
    // so skin swaps that reuse or replace the clump never leave a stale pointer.
    {
        void* currentRwObject = nullptr;
        if (SafeReadMemory(&currentRwObject, reinterpret_cast<const void*>(playerAddress + 32u), sizeof(currentRwObject)) &&
            currentRwObject && currentRwObject != g_lastVerifiedPlayerClump &&
            IsReadableRange(currentRwObject, sizeof(uint32_t))) {
            uint8_t rwType = 0xFF;
            if (SafeReadMemory(&rwType, currentRwObject, sizeof(rwType)) && rwType == 2) {
                g_lastVerifiedPlayerClump = currentRwObject;
            }
        }
    }

    if (modelIndex == g_lastObservedModelIndex) return;

    // A new model must never inherit the previous skin's redirect map. Detach
    // it before file lookup/preflight, so missing or malformed target IFPs
    // cleanly fall back to vanilla animations instead of leaving stale OFYRI
    // or another previously active hierarchy mapped onto the new player.
    DeactivateActiveCustomBlock("observing a different player model", nullptr);

    // Android 2.10 ARM64 layout: CPlaceable occupies 32 bytes, placing
    // CEntity::m_pRwObject at byte offset 32. This is pointer-only telemetry:
    // never inspect RenderWare internals or invoke animation functions here.
    void* candidateRwObject = nullptr;
    const bool rwObjectFieldRead = SafeReadMemory(
        &candidateRwObject,
        reinterpret_cast<const void*>(playerAddress + 32u),
        sizeof(candidateRwObject));
    const bool rwObjectTargetReadable = rwObjectFieldRead && candidateRwObject &&
        IsReadableRange(candidateRwObject, sizeof(uintptr_t));
    WritePluginLog(ANDROID_LOG_INFO, "INFO",
        "Player RenderWare-object probe: fieldOffset=32, fieldReadable=%d, candidate=%p, targetMapped=%d; pointer-only diagnostic.",
        rwObjectFieldRead ? 1 : 0, candidateRwObject, rwObjectTargetReadable ? 1 : 0);
    if (rwObjectTargetReadable) ProbePlayerClump(candidateRwObject);

    void* modelInfo = nullptr;
    const uintptr_t entryAddress = g_modelInfoTable + static_cast<uintptr_t>(modelIndex) * sizeof(uintptr_t);
    if (!SafeReadMemory(&modelInfo, reinterpret_cast<const void*>(entryAddress), sizeof(modelInfo)) || !modelInfo) {
        WritePluginLog(ANDROID_LOG_WARN, "WARN", "Model-info table entry for index %d is null or unreadable; will retry.", modelIndex);
        return;
    }

    char modelName[21] = {};
    const uintptr_t modelInfoAddress = reinterpret_cast<uintptr_t>(modelInfo);
    const uintptr_t nameAddress = modelInfoAddress + 12u;
    const bool nameRangeReadable = nameAddress >= modelInfoAddress &&
        IsReadableRange(reinterpret_cast<const void*>(nameAddress), sizeof(modelName));
    const bool nameRead = nameRangeReadable &&
        SafeReadMemory(modelName, reinterpret_cast<const void*>(nameAddress), sizeof(modelName));
    if (!nameRead || !memchr(modelName, '\0', sizeof(modelName))) {
        if (nameRead) {
            char bytesHex[21 * 3 + 1] = {};
            for (size_t i = 0; i < sizeof(modelName); ++i) {
                snprintf(bytesHex + i * 3, sizeof(bytesHex) - i * 3, "%02X%s",
                         static_cast<unsigned char>(modelName[i]), i + 1 == sizeof(modelName) ? "" : " ");
            }
            WritePluginLog(ANDROID_LOG_WARN, "WARN",
                "Model name for index %d has no NUL in 21 bytes (modelInfo=%p, name=%p, bytes=%s); ABI/layout needs review.",
                modelIndex, modelInfo, reinterpret_cast<void*>(nameAddress), bytesHex);
        } else {
            WritePluginLog(ANDROID_LOG_WARN, "WARN",
                "Model name range for index %d is unreadable (modelInfo=%p, name=%p, rangeReadable=%d); ABI/layout needs review.",
                modelIndex, modelInfo, reinterpret_cast<void*>(nameAddress), nameRangeReadable ? 1 : 0);
        }
        return;
    }

    for (size_t i = 0; modelName[i]; ++i) {
        const unsigned char ch = static_cast<unsigned char>(modelName[i]);
        if (ch < 0x20 || ch > 0x7e) {
            WritePluginLog(ANDROID_LOG_WARN, "WARN", "Model name for index %d contains non-printable data; ignoring this observation.", modelIndex);
            return;
        }
    }

    g_lastObservedModelIndex = modelIndex;
    g_lastObservedModelName.assign(modelName);
    g_loggedModelReadFailure = false;
    WritePluginLog(ANDROID_LOG_INFO, "INFO", "Player model detected: index=%d, model=%s.", modelIndex, modelName);

    std::vector<std::string> packageIfps =
        g_skinResolver.FindMatchingIFPs(g_lastObservedModelName);
    if (packageIfps.empty()) {
        // Previous custom redirects were detached before model-name lookup.
        // A model without a matching loose IFP or skin package remains vanilla.
        WritePluginLog(ANDROID_LOG_INFO, "INFO",
            "No matching loose IFP or skin package found for %s; original game animations remain unchanged.",
            modelName);
    } else {
        constexpr size_t kMaxIFPsPerSkinPackage = 16;
        if (packageIfps.size() > kMaxIFPsPerSkinPackage) {
            WritePluginLog(ANDROID_LOG_WARN, "WARN",
                "Skin package %s contains %zu IFPs; processing only the first %zu to bound memory use.",
                modelName, packageIfps.size(), kMaxIFPsPerSkinPackage);
            packageIfps.resize(kMaxIFPsPerSkinPackage);
        }
        WritePluginLog(ANDROID_LOG_INFO, "INFO",
            "Skin animation package found for %s: %zu IFP file(s); each file will use its own private block and the maps will be merged only for this skin.",
            modelName, packageIfps.size());
        for (const std::string& path : packageIfps) {
            WritePluginLog(ANDROID_LOG_INFO, "INFO",
                "Skin package file [%s]: %s.", modelName, path.c_str());
            InspectMatchedIFP(g_lastObservedModelName, path);
        }
    }
}

static void SyncSkinAnimationOverlayState() {
    // Publish game-thread observations to the render-thread UI. The UI currently
    // reads this state only; do not expose raw game pointers to ImGui.
    g_uiState.activeModelIndex = g_lastObservedModelIndex;
    g_uiState.activeModelName = g_lastObservedModelName.empty() ? "none" : g_lastObservedModelName;
    g_uiState.activePrivateBlock = g_activeCustomBlockName;
    g_uiState.activeBlockIndex = g_activeCustomBlockIndex;
    g_uiState.activeMappedAnims = g_activeHierarchyMap
        ? static_cast<uint32_t>(g_activeHierarchyMap->size()) : 0u;
    g_uiState.customActive = g_activeCustomBlock != nullptr &&
        g_activeHierarchyMap && !g_activeHierarchyMap->empty() && !g_activeCustomBlockName.empty();

    int32_t blocks = -1;
    int32_t animations = -1;
    if (g_numAnimBlocksAddress && g_numAnimBlocksSymbolSize == sizeof(int32_t) &&
        SafeReadMemory(&blocks, reinterpret_cast<const void*>(g_numAnimBlocksAddress), sizeof(blocks)) &&
        blocks >= 0 && blocks <= kMaxAnimBlocks) {
        g_uiState.poolBlocksUsed = blocks;
    }
    if (g_numAnimationsAddress && g_numAnimationsSymbolSize == sizeof(int32_t) &&
        SafeReadMemory(&animations, reinterpret_cast<const void*>(g_numAnimationsAddress), sizeof(animations)) &&
        animations >= 0 && animations <= kMaxAnimHierarchies) {
        g_uiState.poolAnimsUsed = animations;
    }
}

static void ApplyPendingPlayerModel(void* player) {
    const int modelId = g_pendingPlayerModelId.load(std::memory_order_relaxed);
    if (modelId < 0) return;

    if (modelId > 311 || modelId == 74) {
        int expected = modelId;
        g_pendingPlayerModelId.compare_exchange_strong(expected, -1, std::memory_order_relaxed);
        g_restorePlayerModelOnStartup.store(false, std::memory_order_relaxed);
        WritePluginLog(ANDROID_LOG_WARN, "WARN", "Rejected unsupported player skin model ID %d.", modelId);
        g_uiState.lastStatusMessage = "Unsupported player skin model ID.";
        return;
    }

    // A saved choice is restored only after the player object has remained
    // stable for a short period. During startup the game may create a temporary
    // CJ ped and replace it again while loading the actual world.
    if (g_restorePlayerModelOnStartup.load(std::memory_order_relaxed) &&
        g_playerStableFrames < 120u) return;

    if (!g_streamingRequestModel || !g_streamingLoadRequested ||
        !g_pedDeleteRwObject || !g_pedSetModelIndex) {
        if (!g_loggedPlayerModelSymbolsUnavailable) {
            WritePluginLog(ANDROID_LOG_WARN, "WARN",
                "Player skin restore is waiting: required GTA streaming/model symbols are unavailable (RequestModel=%p, LoadAllRequestedModels=%p, DeleteRwObject=%p, SetModelIndex=%p).",
                reinterpret_cast<void*>(g_streamingRequestModel),
                reinterpret_cast<void*>(g_streamingLoadRequested),
                reinterpret_cast<void*>(g_pedDeleteRwObject),
                reinterpret_cast<void*>(g_pedSetModelIndex));
            g_loggedPlayerModelSymbolsUnavailable = true;
        }
        g_uiState.lastStatusMessage = "Waiting for GTA player model functions.";
        return;
    }

    int16_t currentModel = -1;
    if (!SafeReadMemory(&currentModel,
            reinterpret_cast<const uint8_t*>(player) + 50u, sizeof(currentModel))) {
        return;
    }

    if (currentModel == modelId) {
        int expected = modelId;
        g_pendingPlayerModelId.compare_exchange_strong(expected, -1, std::memory_order_relaxed);
        g_restorePlayerModelOnStartup.store(false, std::memory_order_relaxed);
        g_playerModelInFlightId = -1;
        g_playerModelInFlightPed = nullptr;
        g_playerModelVerifyFrames = 0;
        g_playerModelApplyAttempts = 0;
        g_loggedPlayerModelSymbolsUnavailable = false;
        g_uiState.lastStatusMessage = "Player skin #" + std::to_string(modelId) + " restored.";
        WritePluginLog(ANDROID_LOG_INFO, "INFO",
            "Saved player skin restore confirmed: model ID %d is active.", modelId);
        return;
    }

    if (g_playerModelInFlightId != modelId || g_playerModelInFlightPed != player) {
        g_playerModelInFlightId = modelId;
        g_playerModelInFlightPed = player;
        g_playerModelVerifyFrames = 0;
        g_playerModelApplyAttempts = 0;
    } else if (g_playerModelVerifyFrames > 0u) {
        --g_playerModelVerifyFrames;
        return;
    }

    if (g_playerModelApplyAttempts >= 3u) {
        int expected = modelId;
        g_pendingPlayerModelId.compare_exchange_strong(expected, -1, std::memory_order_relaxed);
        g_restorePlayerModelOnStartup.store(false, std::memory_order_relaxed);
        g_playerModelInFlightId = -1;
        g_playerModelInFlightPed = nullptr;
        g_uiState.lastStatusMessage = "Could not restore saved player skin; keeping current model to avoid repeated changes.";
        WritePluginLog(ANDROID_LOG_ERROR, "ERROR",
            "Player skin restore failed after %u attempts: requested=%d, current=%d. No further model writes will be attempted this session.",
            g_playerModelApplyAttempts, modelId, currentModel);
        return;
    }

    // Execute on the game thread. Keep the request pending until the next
    // observations confirm that the requested model really became active.
    g_streamingRequestModel(modelId, 2);
    g_streamingLoadRequested(false);
    g_pedDeleteRwObject(player);
    g_pedSetModelIndex(player, static_cast<unsigned int>(modelId));

    ++g_playerModelApplyAttempts;
    g_playerModelVerifyFrames = 45u;
    g_lastObservedModelIndex = -1;
    g_lastObservedModelName.clear();
    g_lastVerifiedPlayerClump = nullptr;
    g_uiState.lastStatusMessage = "Applying player skin #" + std::to_string(modelId) + "...";
    WritePluginLog(ANDROID_LOG_INFO, "INFO",
        "Player model apply attempt %u/3: requested model ID %d (current model ID %d).",
        g_playerModelApplyAttempts, modelId, currentModel);
}
static void MonitorSavedPlayerModel(void* player) {
    const int savedModelId = g_uiState.playerModelId;
    if (!player || savedModelId < 0 || savedModelId > 311 || savedModelId == 74) {
        g_savedModelMismatchFrames = 0;
        g_savedModelMismatchObserved = -1;
        return;
    }

    int16_t currentModel = -1;
    if (!SafeReadMemory(&currentModel,
            reinterpret_cast<const uint8_t*>(player) + 50u, sizeof(currentModel)) ||
        currentModel < 0 || currentModel > 311 || currentModel == 74) {
        g_savedModelMismatchFrames = 0;
        g_savedModelMismatchObserved = -1;
        return;
    }

    if (currentModel == savedModelId) {
        g_savedModelMismatchFrames = 0;
        g_savedModelMismatchObserved = -1;
        return;
    }

    if (g_savedModelMismatchObserved != currentModel) {
        g_savedModelMismatchObserved = currentModel;
        g_savedModelMismatchFrames = 0;
        WritePluginLog(ANDROID_LOG_INFO, "INFO",
            "Player model differs from saved choice after world transition: current=%d, saved=%d; waiting for the loaded game state to settle.",
            currentModel, savedModelId);
    }

    if (g_savedModelMismatchFrames < 240u) ++g_savedModelMismatchFrames;
    if (g_savedModelMismatchFrames < 240u ||
        g_pendingPlayerModelId.load(std::memory_order_relaxed) >= 0) return;

    g_pendingPlayerModelId.store(savedModelId, std::memory_order_relaxed);
    g_restorePlayerModelOnStartup.store(true, std::memory_order_relaxed);
    g_playerStableFrames = 120u;
    g_playerModelInFlightId = -1;
    g_playerModelInFlightPed = nullptr;
    g_playerModelVerifyFrames = 0;
    g_playerModelApplyAttempts = 0;
    g_savedModelMismatchFrames = 0;
    WritePluginLog(ANDROID_LOG_WARN, "WARN",
        "World-load skin recovery queued: current model=%d, restoring saved model=%d after 240 stable mismatch frames.",
        currentModel, savedModelId);
    g_uiState.lastStatusMessage = "Restoring saved player skin after loading game...";
}

static void HookedGameProcess() {
    if (g_originalGameProcess) {
        reinterpret_cast<GameProcessFn>(g_originalGameProcess)();
    }

    ProcessPendingUnloads(false);
    if (!g_findPlayerPed) {
        damz::ui::SetOverlayGameSessionActive(false);
        return;
    }

    // This call is made from the game's own process loop, not OnModLoad.
    // Observe the returned player pointer using guarded, mapping-checked field reads.
    void* player = g_findPlayerPed(-1);
    if (!player) {
        damz::ui::SetOverlayGameSessionActive(false);
        if (g_lastObservedPlayer) {
            WritePluginLog(ANDROID_LOG_INFO, "INFO", "Player ped became unavailable; resetting player-bound animation state for a world/session transition.");
            DeactivateActiveCustomBlock("player/world reset", nullptr);
            g_lastVerifiedPlayerClump = nullptr;
            g_lastObservedPlayer = nullptr;
            g_lastObservedModelIndex = -1;
            g_lastObservedModelName.clear();
            g_modelProbeFrames = 0;
            g_playerStableFrames = 0;
            g_savedModelMismatchFrames = 0;
            g_savedModelMismatchObserved = -1;
            const int savedModelId = g_uiState.playerModelId;
            if (savedModelId >= 0 && savedModelId <= 311 && savedModelId != 74) {
                g_pendingPlayerModelId.store(savedModelId, std::memory_order_relaxed);
                g_restorePlayerModelOnStartup.store(true, std::memory_order_relaxed);
                g_uiState.lastStatusMessage = "Waiting for loaded game player...";
            }
            SyncSkinAnimationOverlayState();
        }
        if (!g_loggedNullPlayer) {
            WritePluginLog(ANDROID_LOG_INFO, "INFO", "Game-loop probe: FindPlayerPed(-1) currently returns null; waiting for player initialization.");
            g_loggedNullPlayer = true;
        }
        return;
    }

    // Android resume can leave the RenderWare client registered but no longer
    // drawing. Probe from the live game loop even when the cached initialized
    // flag is true; InitializeOverlay() owns the 1.8s stale-draw timeout and
    // performs a safe backend reset/re-init when the render callback is gone.
    static unsigned int overlayRetryFrames = 0;
    if (++overlayRetryFrames >= 120u) {
        overlayRetryFrames = 0;
        EnsureSkinAnimationUI();
    }

    // Keep the floating control available even if the model-info table cannot
    // be resolved; skin/model inspection is independent of UI visibility.
    damz::ui::SetOverlayGameSessionActive(true);

    if (player != g_lastObservedPlayer) {
        WritePluginLog(ANDROID_LOG_INFO, "INFO", "Game-loop probe: local player pointer is available at %p; guarded model-index observation is starting.", player);
        g_lastObservedPlayer = player;
        g_lastObservedModelIndex = -1;
        g_lastObservedModelName.clear();
        g_loggedModelReadFailure = false;
        g_modelProbeFrames = 0;
        g_playerStableFrames = 0;
        g_playerModelInFlightId = -1;
        g_playerModelInFlightPed = nullptr;
        g_playerModelVerifyFrames = 0;
        g_playerModelApplyAttempts = 0;
    } else if (g_playerStableFrames < 1000000u) {
        ++g_playerStableFrames;
    }

    MonitorSavedPlayerModel(player);
    ApplyPendingPlayerModel(player);

    // Poll at a low frequency so skin changes can be detected without scanning
    // /proc/self/maps on every rendered frame.
    if (++g_modelProbeFrames >= 30) {
        g_modelProbeFrames = 0;
        ObservePlayerModel(player);
        SyncSkinAnimationOverlayState();
    }
}

static void WritePluginLog(int priority, const char* level, const char* format, ...) {
    char message[2048];
    va_list args;
    va_start(args, format);
    vsnprintf(message, sizeof(message), format, args);
    va_end(args);

    __android_log_print(priority, LOG_TAG, "%s", message);
    if (!g_logPath[0]) return;

    char timestamp[32] = "time-unavailable";
    const time_t now = time(nullptr);
    struct tm localTime {};
    if (now != static_cast<time_t>(-1) && localtime_r(&now, &localTime))
        strftime(timestamp, sizeof(timestamp), "%Y-%m-%d %H:%M:%S", &localTime);

    char line[2304];
    const int length = snprintf(line, sizeof(line), "[%s] [%s] %s\n", timestamp, level, message);
    if (length <= 0) return;

    const int fd = open(g_logPath, O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0600);
    if (fd < 0) {
        __android_log_print(ANDROID_LOG_WARN, LOG_TAG, "Cannot open plugin log file (%d): %s", errno, g_logPath);
        return;
    }

    size_t written = 0;
    const size_t total = static_cast<size_t>(length) < sizeof(line)
        ? static_cast<size_t>(length) : sizeof(line) - 1;
    while (written < total) {
        const ssize_t result = write(fd, line + written, total - written);
        if (result <= 0) break;
        written += static_cast<size_t>(result);
    }
    close(fd);
}

#define LOGI(...) WritePluginLog(ANDROID_LOG_INFO, "INFO", __VA_ARGS__)
#define LOGW(...) WritePluginLog(ANDROID_LOG_WARN, "WARN", __VA_ARGS__)

static bool TryLogDirectory(const char* basePath, const char* suffix, const char* source) {
    if (!aml || !basePath || !*basePath) return false;

    std::string directory(basePath);
    if (suffix && *suffix) {
        if (!directory.empty() && directory.back() != '/') directory += '/';
        directory += suffix;
    }

    if (!aml->CreateDirRecursive(directory.c_str())) {
        __android_log_print(ANDROID_LOG_WARN, LOG_TAG, "Cannot create log directory from %s: %s", source, directory.c_str());
        return false;
    }

    char candidate[PATH_MAX];
    const int n = snprintf(candidate, sizeof(candidate), "%s/DamzSkinAnimation.log", directory.c_str());
    if (n <= 0 || static_cast<size_t>(n) >= sizeof(candidate)) return false;

    const int fd = open(candidate, O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0600);
    if (fd < 0) {
        __android_log_print(ANDROID_LOG_WARN, LOG_TAG, "Log file open failed from %s (errno=%d): %s", source, errno, candidate);
        return false;
    }

    const char* marker = "[INFO] File logger initialized.\n";
    (void)write(fd, marker, strlen(marker));
    close(fd);
    snprintf(g_logPath, sizeof(g_logPath), "%s", candidate);
    __android_log_print(ANDROID_LOG_INFO, LOG_TAG, "File log path selected (%s): %s", source, g_logPath);
    return true;
}

static void InitializeFileLog() {
    if (g_fileLogInitialized || !aml) return;
    g_fileLogInitialized = true;

    // Prefer the visible game files directory, then AML config/private paths.
    if (TryLogDirectory(aml->GetAndroidDataPath(), "DamzMods/SkinAnimation", "Android data/files") ||
        TryLogDirectory(aml->GetConfigPath(), "DamzMods/SkinAnimation", "AML config") ||
        TryLogDirectory(aml->GetDataPath(), "DamzMods/SkinAnimation", "app private data")) {
        LOGI("Persistent file logging is active.");
    } else {
        __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, "Could not create plugin log in any AML-provided directory.");
    }
}

static void AddPathIfValid(const char* basePath, const char* suffix, const char* label) {
    if (!basePath || !*basePath) return;
    std::string path(basePath);
    if (suffix && *suffix) {
        if (!path.empty() && path.back() != '/') path += '/';
        path += suffix;
    }
    g_skinResolver.AddRoot(path);
    LOGI("Animation search root (%s): %s", label, path.c_str());
}

static void ProbeGameSymbol(uintptr_t gameLib, const char* symbol, const char* label) {
    const uintptr_t address = aml->GetSym(gameLib, symbol);
    if (address) {
        // AML 1.4 exposes this non-invasive xDL metadata query. A zero size can
        // mean the active loader does not provide symbol-size metadata; it is
        // never treated as permission to read the symbol's target memory.
        const size_t symbolSize = aml->GetSymSizeXDL(reinterpret_cast<void*>(address));
        LOGI("%s dynamic symbol resolved at %p (xDL symbol size: %lu bytes); runtime call/read is not enabled",
             label, reinterpret_cast<void*>(address), static_cast<unsigned long>(symbolSize));
    } else {
        LOGW("%s is not exported in the dynamic symbol table", label);
    }
}

ON_MOD_PRELOAD() {
    if (!aml) {
        __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, "OnModPreLoad called but AML interface is null.");
        return;
    }
    InitializeFileLog();
    LOGI("OnModPreLoad entered.");
}

static void InstallSkinAnimationOverlay() {
    Events::shutdownRwEvent += ShutdownSkinAnimationUI;
    Events::initRwEvent += EnsureSkinAnimationUI;
    Events::drawingEvent.after += EnsureSkinAnimationUI;
    EnsureSkinAnimationUI();
}


ON_MOD_LOAD() {
    if (!aml) {
        __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, "OnModLoad called but AML interface is null.");
        return;
    }

    InitializeFileLog();
    LoadPreferences();
    LOGI("OnModLoad entered.");
    InstallSkinAnimationOverlay();

    const uintptr_t gameLib = aml->GetLib("libGTASA.so");
    if (!gameLib) {
        LOGW("libGTASA.so handle is not available; live player detection and native IFP streaming remain disabled");
    } else {
        const uintptr_t findPlayerPedAddress = aml->GetSym(gameLib, "_Z13FindPlayerPedi");
        g_streamingRequestModel = reinterpret_cast<StreamingRequestModelFn>(
            aml->GetSym(gameLib, "_ZN10CStreaming12RequestModelEii"));
        g_streamingLoadRequested = reinterpret_cast<StreamingLoadRequestedFn>(
            aml->GetSym(gameLib, "_ZN10CStreaming22LoadAllRequestedModelsEb"));
        g_pedDeleteRwObject = reinterpret_cast<PedDeleteRwObjectFn>(
            aml->GetSym(gameLib, "_ZN4CPed14DeleteRwObjectEv"));
        g_pedSetModelIndex = reinterpret_cast<PedSetModelIndexFn>(
            aml->GetSym(gameLib, "_ZN4CPed13SetModelIndexEj"));
        g_modelInfoTable = aml->GetSym(gameLib, "_ZN10CModelInfo16ms_modelInfoPtrsE");
        g_modelInfoTableSize = g_modelInfoTable
            ? aml->GetSymSizeXDL(reinterpret_cast<void*>(g_modelInfoTable)) : 0;
        g_numAnimationsAddress = aml->GetSym(gameLib, "_ZN12CAnimManager16ms_numAnimationsE");
        g_numAnimBlocksAddress = aml->GetSym(gameLib, "_ZN12CAnimManager16ms_numAnimBlocksE");
        g_clumpOffsetAddress = aml->GetSym(gameLib, "ClumpOffset");
        g_clumpOffsetSymbolSize = g_clumpOffsetAddress
            ? aml->GetSymSizeXDL(reinterpret_cast<void*>(g_clumpOffsetAddress)) : 0;
        g_numAnimationsSymbolSize = g_numAnimationsAddress
            ? aml->GetSymSizeXDL(reinterpret_cast<void*>(g_numAnimationsAddress)) : 0;
        g_numAnimBlocksSymbolSize = g_numAnimBlocksAddress
            ? aml->GetSymSizeXDL(reinterpret_cast<void*>(g_numAnimBlocksAddress)) : 0;
        g_rwStreamOpen = reinterpret_cast<RwStreamOpenFn>(aml->GetSym(gameLib, "_Z12RwStreamOpen12RwStreamType18RwStreamAccessTypePKv"));
        g_rwStreamClose = reinterpret_cast<RwStreamCloseFn>(aml->GetSym(gameLib, "_Z13RwStreamCloseP8RwStreamPv"));
        g_loadAnimFile = reinterpret_cast<LoadAnimFileStreamFn>(aml->GetSym(gameLib, "_ZN12CAnimManager12LoadAnimFileEP8RwStreambPA32_Kc"));
        g_getAnimBlock = reinterpret_cast<GetAnimationBlockFn>(aml->GetSym(gameLib, "_ZN12CAnimManager17GetAnimationBlockEPKc"));
        g_getAnimBlockIndex = reinterpret_cast<GetAnimationBlockIndexFn>(aml->GetSym(gameLib, "_ZN12CAnimManager22GetAnimationBlockIndexEPKc"));
        g_getAnimationByBlock = reinterpret_cast<GetAnimationByBlockFn>(aml->GetSym(gameLib, "_ZN12CAnimManager12GetAnimationEPKcPK10CAnimBlock"));
        g_addAnimBlockRef = reinterpret_cast<AddAnimBlockRefFn>(aml->GetSym(gameLib, "_ZN12CAnimManager15AddAnimBlockRefEi"));
        g_removeAnimBlockRef = reinterpret_cast<RemoveAnimBlockRefFn>(aml->GetSym(gameLib, "_ZN12CAnimManager18RemoveAnimBlockRefEi"));
        g_removeAnimBlock = reinterpret_cast<RemoveAnimBlockFn>(aml->GetSym(gameLib, "_ZN12CAnimManager15RemoveAnimBlockEi"));
        g_blendAnimationHier = reinterpret_cast<BlendAnimationHierFn>(aml->GetSym(gameLib, "_ZN12CAnimManager14BlendAnimationEP7RpClumpP19CAnimBlendHierarchyif"));
        g_addAnimationHier = reinterpret_cast<AddAnimationHierFn>(aml->GetSym(gameLib, "_ZN12CAnimManager12AddAnimationEP7RpClumpP19CAnimBlendHierarchyi"));
        g_getAnimAssociationById = reinterpret_cast<GetAnimAssociationByIdFn>(aml->GetSym(gameLib, "_ZN12CAnimManager18GetAnimAssociationE12AssocGroupId11AnimationId"));
        g_imGonnaUseStreamingMemory = reinterpret_cast<StreamingVoidFn>(aml->GetSym(gameLib, "_ZN10CStreaming25ImGonnaUseStreamingMemoryEv"));
        g_haveUsedStreamingMemory = reinterpret_cast<StreamingVoidFn>(aml->GetSym(gameLib, "_ZN10CStreaming24IHaveUsedStreamingMemoryEv"));
        ProbeGameSymbol(gameLib, "_Z13FindPlayerPedi", "FindPlayerPed(int)");
        ProbeGameSymbol(gameLib, "_ZN10CStreaming12RequestModelEii", "CStreaming::RequestModel(int, int)");
        ProbeGameSymbol(gameLib, "_ZN10CStreaming22LoadAllRequestedModelsEb", "CStreaming::LoadAllRequestedModels(bool)");
        ProbeGameSymbol(gameLib, "_ZN4CPed14DeleteRwObjectEv", "CPed::DeleteRwObject()");
        ProbeGameSymbol(gameLib, "_ZN4CPed13SetModelIndexEj", "CPed::SetModelIndex(unsigned int)");
        ProbeGameSymbol(gameLib, "_ZN5CGame7ProcessEv", "CGame::Process()");
        ProbeGameSymbol(gameLib, "_ZN10CModelInfo16ms_modelInfoPtrsE", "CModelInfo::ms_modelInfoPtrs (model-info pointer table)");

        const uintptr_t gameProcessAddress = aml->GetSym(gameLib, "_ZN5CGame7ProcessEv");
        if (findPlayerPedAddress && gameProcessAddress) {
            g_findPlayerPed = reinterpret_cast<FindPlayerPedFn>(findPlayerPedAddress);
            if (aml->Hook(reinterpret_cast<void*>(gameProcessAddress),
                          reinterpret_cast<void*>(&HookedGameProcess),
                          &g_originalGameProcess)) {
                LOGI("Game-loop probe hook installed on CGame::Process; local-player pointer observation is enabled without dereferencing it.");
            } else {
                g_findPlayerPed = nullptr;
                LOGW("Could not install CGame::Process hook; no player function will be called.");
            }
        } else {
            LOGW("Game-loop probe not installed: CGame::Process or FindPlayerPed symbol is unavailable.");
        }
        ProbeGameSymbol(gameLib, "_ZN10CStreaming14AddImageToListEPKcb", "CStreaming::AddImageToList(char const*, bool)");
        ProbeGameSymbol(gameLib, "_ZN10CStreaming15LoadCdDirectoryEPKci", "CStreaming::LoadCdDirectory(char const*, int)");
        ProbeGameSymbol(gameLib, "_Z12RwStreamOpen12RwStreamType18RwStreamAccessTypePKv", "RwStreamOpen");
        ProbeGameSymbol(gameLib, "_Z13RwStreamCloseP8RwStreamPv", "RwStreamClose");
        ProbeGameSymbol(gameLib, "_ZN12CAnimManager12LoadAnimFileEP8RwStreambPKA32_c", "CAnimManager::LoadAnimFile(RwStream*, bool, char const (*)[32]) [PKA32_c]");
        ProbeGameSymbol(gameLib, "_ZN12CAnimManager12LoadAnimFileEP8RwStreambPA32_Kc", "CAnimManager::LoadAnimFile(RwStream*, bool, char const (*)[32]) [PA32_Kc]");
        ProbeGameSymbol(gameLib, "_ZN12CAnimManager12LoadAnimFileEP8RwStreambPA32_c", "CAnimManager::LoadAnimFile(RwStream*, bool, char (*)[32])");
        ProbeGameSymbol(gameLib, "_ZN12CAnimManager12LoadAnimFileEP8RwStreambPKc", "CAnimManager::LoadAnimFile(RwStream*, bool, char const*)");
        ProbeGameSymbol(gameLib, "_ZN12CAnimManager12LoadAnimFileEPKc", "CAnimManager::LoadAnimFile(char const*)");
        ProbeGameSymbol(gameLib, "_ZN12CAnimManager13LoadAnimFilesEv", "CAnimManager::LoadAnimFiles()");
        ProbeGameSymbol(gameLib, "_ZN10CStreaming17RequestAnimationsEii", "CStreaming::RequestAnimations(int, int)");
        ProbeGameSymbol(gameLib, "_ZN10CStreaming16RemoveAnimationsEi", "CStreaming::RemoveAnimations(int)");
        ProbeGameSymbol(gameLib, "_ZN10CStreaming13MakeSpaceForEi", "CStreaming::MakeSpaceFor(int)");
        ProbeGameSymbol(gameLib, "_ZN10CStreaming25ImGonnaUseStreamingMemoryEv", "CStreaming::ImGonnaUseStreamingMemory()");
        ProbeGameSymbol(gameLib, "_ZN10CStreaming24IHaveUsedStreamingMemoryEv", "CStreaming::IHaveUsedStreamingMemory()");
        ProbeGameSymbol(gameLib, "_ZN12CAnimManager17GetAnimationBlockEPKc", "CAnimManager::GetAnimationBlock(char const*)");
        ProbeGameSymbol(gameLib, "_ZN12CAnimManager12GetAnimationEPKcPK10CAnimBlock", "CAnimManager::GetAnimation(char const*, CAnimBlock const*)");
        ProbeGameSymbol(gameLib, "_ZN12CAnimManager14BlendAnimationEP7RpClumpP19CAnimBlendHierarchyif", "CAnimManager::BlendAnimation(RpClump*, CAnimBlendHierarchy*, int, float)");
        ProbeGameSymbol(gameLib, "_ZN12CAnimManager14BlendAnimationEP7RpClump12AssocGroupId11AnimationIdf", "CAnimManager::BlendAnimation(RpClump*, AssocGroupId, AnimationId, float)");
        ProbeGameSymbol(gameLib, "_ZN12CAnimManager12AddAnimationEP7RpClumpP19CAnimBlendHierarchyi", "CAnimManager::AddAnimation(RpClump*, CAnimBlendHierarchy*, int)");
        ProbeGameSymbol(gameLib, "_ZN12CAnimManager12AddAnimationEP7RpClump12AssocGroupId11AnimationId", "CAnimManager::AddAnimation(RpClump*, AssocGroupId, AnimationId)");
        ProbeGameSymbol(gameLib, "_ZN12CAnimManager19AddAnimationAndSyncEP7RpClumpP21CAnimBlendAssociation12AssocGroupId11AnimationId", "CAnimManager::AddAnimationAndSync(RpClump*, CAnimBlendAssociation*, AssocGroupId, AnimationId)");
        ProbeGameSymbol(gameLib, "_ZN12CAnimManager18GetAnimAssociationE12AssocGroupId11AnimationId", "CAnimManager::GetAnimAssociation(AssocGroupId, AnimationId)");
        ProbeGameSymbol(gameLib, "_ZN12CAnimManager18GetAnimAssociationE12AssocGroupIdPKc", "CAnimManager::GetAnimAssociation(AssocGroupId, char const*)");

        const uintptr_t blendHierAddr = aml->GetSym(gameLib, "_ZN12CAnimManager14BlendAnimationEP7RpClumpP19CAnimBlendHierarchyif");
        if (blendHierAddr) {
            if (aml->Hook(reinterpret_cast<void*>(blendHierAddr),
                          reinterpret_cast<void*>(&HookedBlendAnimationHier),
                          &g_originalBlendAnimationHier)) {
                LOGI("Hook installed on CAnimManager::BlendAnimation(RpClump*, CAnimBlendHierarchy*, int, float) for per-skin hierarchy override.");
            } else {
                LOGW("Failed to hook CAnimManager::BlendAnimation(hier).");
            }
        }
        const uintptr_t blendGroupAddr = aml->GetSym(gameLib, "_ZN12CAnimManager14BlendAnimationEP7RpClump12AssocGroupId11AnimationIdf");
        if (blendGroupAddr) {
            if (aml->Hook(reinterpret_cast<void*>(blendGroupAddr),
                          reinterpret_cast<void*>(&HookedBlendAnimationGroup),
                          &g_originalBlendAnimationGroup)) {
                LOGI("Group override hook installed on CAnimManager::BlendAnimation(group).");
            }
        }
        const uintptr_t addGroupAddr = aml->GetSym(gameLib, "_ZN12CAnimManager12AddAnimationEP7RpClump12AssocGroupId11AnimationId");
        if (addGroupAddr) {
            if (aml->Hook(reinterpret_cast<void*>(addGroupAddr),
                          reinterpret_cast<void*>(&HookedAddAnimationGroup),
                          &g_originalAddAnimationGroup)) {
                LOGI("Group override hook installed on CAnimManager::AddAnimation(group).");
            }
        }
        const uintptr_t addSyncAddr = aml->GetSym(gameLib, "_ZN12CAnimManager19AddAnimationAndSyncEP7RpClumpP21CAnimBlendAssociation12AssocGroupId11AnimationId");
        if (addSyncAddr) {
            if (aml->Hook(reinterpret_cast<void*>(addSyncAddr),
                          reinterpret_cast<void*>(&HookedAddAnimationAndSyncGroup),
                          &g_originalAddAnimationAndSyncGroup)) {
                LOGI("Group override hook installed on CAnimManager::AddAnimationAndSync(group).");
            }
        }
        ProbeGameSymbol(gameLib, "_ZN12CAnimManager17RegisterAnimBlockEPKc", "CAnimManager::RegisterAnimBlock(char const*)");
        ProbeGameSymbol(gameLib, "_ZN12CAnimManager15AddAnimBlockRefEi", "CAnimManager::AddAnimBlockRef(int)");
        ProbeGameSymbol(gameLib, "_ZN12CAnimManager18RemoveAnimBlockRefEi", "CAnimManager::RemoveAnimBlockRef(int)");
        ProbeGameSymbol(gameLib, "_ZN12CAnimManager22GetAnimationBlockIndexEPKc", "CAnimManager::GetAnimationBlockIndex(char const*)");
        ProbeGameSymbol(gameLib, "_ZN12CAnimManager15RemoveAnimBlockEi", "CAnimManager::RemoveAnimBlock(int)");
        ProbeGameSymbol(gameLib, "_ZN12CAnimManager16ms_numAnimationsE", "CAnimManager::ms_numAnimations");
        ProbeGameSymbol(gameLib, "_ZN12CAnimManager16ms_numAnimBlocksE", "CAnimManager::ms_numAnimBlocks");
        ProbeGameSymbol(gameLib, "_ZN12CAnimManager14ms_aAnimationsE", "CAnimManager::ms_aAnimations");
        ProbeGameSymbol(gameLib, "_ZN12CAnimManager14ms_aAnimBlocksE", "CAnimManager::ms_aAnimBlocks");
        ProbeGameSymbol(gameLib, "_Z30RpAnimBlendClumpIsInitializedP7RpClump", "RpAnimBlendClumpIsInitialized(RpClump*)");
        ProbeGameSymbol(gameLib, "ClumpOffset", "RenderWare animation-clump plugin offset");
    }

    g_skinResolver.ClearRoots();
    g_skinResolver.SetRecursive(true);
    // User animation packs are stored under Android/data/<package>/files/... .
    // Search this visible files directory first so loose skin-named IFPs are found.
    AddPathIfValid(aml->GetAndroidDataPath(), "DamzMods/SkinAnimation/Animations", "Android data/files");
    AddPathIfValid(aml->GetConfigPath(), "DamzMods/SkinAnimation/Animations", "AML config");
    // These roots are package-aware: direct <model>.ifp files still work, and
    // every IFP inside Animations/<MODEL>/ belongs exclusively to that model.
    // Re-add the same roots as package-aware; AddPackageRoot upgrades existing entries.
    if (aml->GetAndroidDataPath() && *aml->GetAndroidDataPath()) {
        const std::string packageRoot = std::string(aml->GetAndroidDataPath()) +
            "/DamzMods/SkinAnimation/Animations";
        g_skinResolver.AddPackageRoot(packageRoot);
    }
    if (aml->GetConfigPath() && *aml->GetConfigPath()) {
        const std::string packageRoot = std::string(aml->GetConfigPath()) +
            "/DamzMods/SkinAnimation/Animations";
        g_skinResolver.AddPackageRoot(packageRoot);
    }
    AddPathIfValid(aml->GetAndroidDataRootPath(), "mods", "AML external mods");
    AddPathIfValid(aml->GetAndroidDataPath(), "modloader", "Android Mod Loader files");
    AddPathIfValid(aml->GetInternalModsPath(), nullptr, "AML internal mods");
    g_uiState.detectedIfpFiles = g_skinResolver.FindAllIFPs();
    LOGI("Skin Manager inventory: %zu IFP files discovered.", g_uiState.detectedIfpFiles.size());

    LOGI("Bootstrap ready. Resolver initialized with per-skin IFP package folders and loose model-named IFP compatibility. Each package file receives a unique private block; active hierarchy maps are merged only within the detected skin. Locomotion redirect remains zero-mutation and flag-preserving.");
}
