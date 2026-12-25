#include <mod/amlmod.h>
#include <android/log.h>
#include <fcntl.h>
#include <limits.h>
#include <stdarg.h>
#include <stdio.h>
#include <string>
#include <time.h>
#include <unistd.h>
#include "SkinNameResolver.h"

#define LOG_TAG "DamzSkinAnimation"

MYMOD(net.damz.skinanimation64, DamzSkinAnimation, 0.1.2, DamzMods)

static SkinNameResolver g_skinResolver;
static char g_logPath[PATH_MAX] = {};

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
    if (now != static_cast<time_t>(-1) && localtime_r(&now, &localTime)) {
        strftime(timestamp, sizeof(timestamp), "%Y-%m-%d %H:%M:%S", &localTime);
    }

    char line[2304];
    const int length = snprintf(line, sizeof(line), "[%s] [%s] %s\n", timestamp, level, message);
    if (length <= 0) return;

    const int fd = open(g_logPath, O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0600);
    if (fd < 0) {
        __android_log_print(ANDROID_LOG_WARN, LOG_TAG, "Cannot open plugin log file: %s", g_logPath);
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

static void InitializeFileLog() {
    if (!aml) return;
    const char* configPath = aml->GetConfigPath();
    if (!configPath || !*configPath) {
        __android_log_print(ANDROID_LOG_WARN, LOG_TAG, "AML config path unavailable; file logging disabled");
        return;
    }

    std::string directory(configPath);
    if (!directory.empty() && directory.back() != '/') directory += '/';
    directory += "DamzMods/SkinAnimation";

    if (!aml->CreateDirRecursive(directory.c_str())) {
        __android_log_print(ANDROID_LOG_WARN, LOG_TAG, "Cannot create log directory: %s", directory.c_str());
        return;
    }

    const int pathLength = snprintf(g_logPath, sizeof(g_logPath), "%s/DamzSkinAnimation.log", directory.c_str());
    if (pathLength <= 0 || static_cast<size_t>(pathLength) >= sizeof(g_logPath)) {
        g_logPath[0] = '\0';
        __android_log_print(ANDROID_LOG_WARN, LOG_TAG, "Plugin log path is too long");
        return;
    }

    LOGI("File logging initialized: %s", g_logPath);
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
        LOGI("%s dynamic symbol resolved at %p; runtime call is not enabled",
             label, reinterpret_cast<void*>(address));
    } else {
        LOGW("%s is not exported in the dynamic symbol table", label);
    }
}

ON_MOD_LOAD() {
    if (!aml) {
        __android_log_print(ANDROID_LOG_WARN, LOG_TAG, "AML interface unavailable; plugin bootstrap aborted");
        return;
    }

    InitializeFileLog();
    LOGI("Plugin ON_MOD_LOAD entered.");

    // Read-only symbol availability probes. No function pointer is called or hooked.
    const uintptr_t gameLib = aml->GetLib("libGTASA.so");
    if (!gameLib) {
        LOGW("libGTASA.so handle is not available; live player detection and native IFP streaming remain disabled");
    } else {
        ProbeGameSymbol(gameLib, "_Z13FindPlayerPedi", "FindPlayerPed(int)");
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

    LOGI("Bootstrap ready. Resolver initialized; live skin detection and IFP registration are not enabled yet.");
}
