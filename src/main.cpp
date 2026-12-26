#include <mod/amlmod.h>
#include <android/log.h>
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
#include "SkinNameResolver.h"
#include "IFPInspector.h"
#include "IFPBlockRewriter.h"
#include "AnimationPoolBudget.h"
#include <vector>

#define LOG_TAG "DamzSkinAnimation"

MYMOD(net.damz.skinanimation64, DamzSkinAnimation, 0.1.8, DamzMods)

static SkinNameResolver g_skinResolver;
static char g_logPath[PATH_MAX] = {};
static bool g_fileLogInitialized = false;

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

static bool SafeReadMemory(void* destination, const void* source, size_t size) {
    if (!destination || !IsReadableRange(source, size)) return false;
    memcpy(destination, source, size);
    return true;
}

static std::string MakePrivateBlockName(const std::string& modelName) {
    uint32_t hash = 2166136261u;
    std::string prefix;
    for (unsigned char ch : modelName) {
        const unsigned char upper = (ch >= 'a' && ch <= 'z') ? static_cast<unsigned char>(ch - 'a' + 'A') : ch;
        hash ^= upper;
        hash *= 16777619u;
        if (prefix.size() < 8 && ((upper >= 'A' && upper <= 'Z') || (upper >= '0' && upper <= '9') || upper == '_'))
            prefix.push_back(static_cast<char>(upper));
    }
    if (prefix.empty()) prefix = "SKIN";
    char suffix[5] = {};
    snprintf(suffix, sizeof(suffix), "%04X", static_cast<unsigned int>(hash & 0xFFFFu));
    return std::string("D") + prefix + suffix;
}

static void PrepareIsolatedIFPCopy(const std::string& modelName, const std::string& sourcePath) {
    if (!aml) return;
    const char* androidFiles = aml->GetAndroidDataPath();
    if (!androidFiles || !*androidFiles) {
        WritePluginLog(ANDROID_LOG_WARN, "WARN", "Private IFP preparation skipped: Android files path is unavailable.");
        return;
    }
    const std::string directory = std::string(androidFiles) + "/DamzMods/SkinAnimation/Prepared";
    if (!aml->CreateDirRecursive(directory.c_str())) {
        WritePluginLog(ANDROID_LOG_WARN, "WARN", "Private IFP preparation skipped: cannot create %s.", directory.c_str());
        return;
    }
    const std::string blockName = MakePrivateBlockName(modelName);
    const std::string outputPath = directory + "/" + blockName + ".ifp";
    std::string error;
    if (!RewriteANP23BlockName(sourcePath, outputPath, blockName, &error)) {
        WritePluginLog(ANDROID_LOG_WARN, "WARN", "Private IFP copy preparation failed for %s (%s): %s; source file was preserved.", modelName.c_str(), blockName.c_str(), error.c_str());
        return;
    }
    IFPMetadata prepared;
    if (!InspectIFPHeader(outputPath, prepared, &error) || prepared.blockName != blockName) {
        WritePluginLog(ANDROID_LOG_ERROR, "ERROR", "Private IFP copy verification failed for %s: %s.", modelName.c_str(), error.c_str());
        return;
    }
    WritePluginLog(ANDROID_LOG_INFO, "INFO", "Private IFP copy prepared and verified: model=%s, privateBlock=%s, path=%s. This is disk preparation only; game animation pools and player associations remain untouched.", modelName.c_str(), blockName.c_str(), outputPath.c_str());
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
        PrepareIsolatedIFPCopy(modelName, path);
    } else {
        WritePluginLog(ANDROID_LOG_INFO, "INFO", "IFP preflight: detailed animation inventory is currently enabled only for ANP3; native loading remains blocked.");
    }
    WritePluginLog(ANDROID_LOG_INFO, "INFO", "IFP preflight complete for %s; no game animation pools, streaming tables, or player associations were modified.", modelName.c_str());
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

    WritePluginLog(ANDROID_LOG_INFO, "INFO",
        "Player clump ABI probe: type=rpCLUMP, ClumpOffset=%d, pluginData=%p, numBones=%d, framesPtr=%p, framesMapped=%d, plausible=%d. Read-only; no RenderWare or animation APIs called.",
        clumpOffset, blendData, numBones, frameArrayPtr, frameArrayMapped ? 1 : 0,
        (numBones > 0 && numBones <= 256) ? 1 : 0);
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

    if (modelIndex == g_lastObservedModelIndex) return;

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

    const std::string ifpPath = g_skinResolver.ResolveIFP(g_lastObservedModelName);
    if (ifpPath.empty()) {
        WritePluginLog(ANDROID_LOG_INFO, "INFO", "No matching %s.ifp found in configured animation roots; original game animations remain unchanged.", modelName);
    } else {
        WritePluginLog(ANDROID_LOG_INFO, "INFO", "Matching animation file found for %s: %s; starting read-only IFP preflight.", modelName, ifpPath.c_str());
        InspectMatchedIFP(g_lastObservedModelName, ifpPath);
    }
}

static void HookedGameProcess() {
    if (g_originalGameProcess) {
        reinterpret_cast<GameProcessFn>(g_originalGameProcess)();
    }

    if (!g_findPlayerPed) return;

    // This call is made from the game's own process loop, not OnModLoad.
    // Observe the returned player pointer using guarded, mapping-checked field reads.
    void* player = g_findPlayerPed(-1);
    if (!player) {
        if (!g_loggedNullPlayer) {
            WritePluginLog(ANDROID_LOG_INFO, "INFO", "Game-loop probe: FindPlayerPed(-1) currently returns null; waiting for player initialization.");
            g_loggedNullPlayer = true;
        }
        return;
    }

    if (player != g_lastObservedPlayer) {
        WritePluginLog(ANDROID_LOG_INFO, "INFO", "Game-loop probe: local player pointer is available at %p; guarded model-index observation is starting.", player);
        g_lastObservedPlayer = player;
        g_lastObservedModelIndex = -1;
        g_lastObservedModelName.clear();
        g_loggedModelReadFailure = false;
        g_modelProbeFrames = 0;
    }

    // Poll at a low frequency so skin changes can be detected without scanning
    // /proc/self/maps on every rendered frame.
    if (++g_modelProbeFrames >= 30) {
        g_modelProbeFrames = 0;
        ObservePlayerModel(player);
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

ON_MOD_LOAD() {
    if (!aml) {
        __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, "OnModLoad called but AML interface is null.");
        return;
    }

    InitializeFileLog();
    LOGI("OnModLoad entered.");

    const uintptr_t gameLib = aml->GetLib("libGTASA.so");
    if (!gameLib) {
        LOGW("libGTASA.so handle is not available; live player detection and native IFP streaming remain disabled");
    } else {
        const uintptr_t findPlayerPedAddress = aml->GetSym(gameLib, "_Z13FindPlayerPedi");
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
        ProbeGameSymbol(gameLib, "_Z13FindPlayerPedi", "FindPlayerPed(int)");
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
    AddPathIfValid(aml->GetAndroidDataRootPath(), "mods", "AML external mods");
    AddPathIfValid(aml->GetAndroidDataPath(), "modloader", "Android Mod Loader files");
    AddPathIfValid(aml->GetInternalModsPath(), nullptr, "AML internal mods");

    LOGI("Bootstrap ready. Resolver initialized; after CGame::Process returns the hook observes FindPlayerPed(-1), then performs guarded reads of candidate model-index/name fields only when their ranges are readable. Matching IFP discovery is enabled; native IFP loading and animation playback remain disabled.");
}
