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
#include "SkinNameResolver.h"

#define LOG_TAG "DamzSkinAnimation"

MYMOD(net.damz.skinanimation64, DamzSkinAnimation, 0.1.6, DamzMods)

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

static void WritePluginLog(int priority, const char* level, const char* format, ...);

static void HookedGameProcess() {
    if (g_originalGameProcess) {
        reinterpret_cast<GameProcessFn>(g_originalGameProcess)();
    }

    if (!g_findPlayerPed) return;

    // This call is made from the game's own process loop, not OnModLoad.
    // Do not dereference the returned pointer in this diagnostic stage.
    void* player = g_findPlayerPed(-1);
    if (!player) {
        if (!g_loggedNullPlayer) {
            WritePluginLog(ANDROID_LOG_INFO, "INFO", "Game-loop probe: FindPlayerPed(-1) currently returns null; waiting for player initialization.");
            g_loggedNullPlayer = true;
        }
        return;
    }

    if (player != g_lastObservedPlayer) {
        WritePluginLog(ANDROID_LOG_INFO, "INFO", "Game-loop probe: local player pointer is available at %p; pointer contents are NOT read yet.", player);
        g_lastObservedPlayer = player;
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
        ProbeGameSymbol(gameLib, "_ZN12CAnimManager12LoadAnimFileEP8RwStreambPKA32_c", "CAnimManager::LoadAnimFile(RwStream*, bool, char const (*)[32])");
        ProbeGameSymbol(gameLib, "_ZN12CAnimManager17GetAnimationBlockEPKc", "CAnimManager::GetAnimationBlock(char const*)");
        ProbeGameSymbol(gameLib, "_ZN12CAnimManager12GetAnimationEPKcPK10CAnimBlock", "CAnimManager::GetAnimation(char const*, CAnimBlock const*)");
        ProbeGameSymbol(gameLib, "_ZN12CAnimManager14BlendAnimationEP7RpClumpP19CAnimBlendHierarchyif", "CAnimManager::BlendAnimation(RpClump*, CAnimBlendHierarchy*, int, float)");
        ProbeGameSymbol(gameLib, "_ZN12CAnimManager17ms_numAnimationsE", "CAnimManager::ms_numAnimations");
        ProbeGameSymbol(gameLib, "_ZN12CAnimManager16ms_numAnimBlocksE", "CAnimManager::ms_numAnimBlocks");
        ProbeGameSymbol(gameLib, "_ZN12CAnimManager14ms_aAnimationsE", "CAnimManager::ms_aAnimations");
        ProbeGameSymbol(gameLib, "_ZN12CAnimManager14ms_aAnimBlocksE", "CAnimManager::ms_aAnimBlocks");
    }

    g_skinResolver.ClearRoots();
    g_skinResolver.SetRecursive(true);
    AddPathIfValid(aml->GetConfigPath(), "DamzMods/SkinAnimation/Animations", "AML config");
    AddPathIfValid(aml->GetAndroidDataRootPath(), "mods", "AML external mods");
    AddPathIfValid(aml->GetAndroidDataPath(), "modloader", "Android Mod Loader files");
    AddPathIfValid(aml->GetInternalModsPath(), nullptr, "AML internal mods");

    LOGI("Bootstrap ready. Resolver initialized; game-loop probe may call FindPlayerPed(-1) only after CGame::Process returns. It logs pointer availability only; no game-object memory is dereferenced and model-info access/live skin detection remain disabled pending verified Android 2.10 ABI.");
}
