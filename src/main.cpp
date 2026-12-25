#include <mod/amlmod.h>
#include <android/log.h>
#include <string>
#include "SkinNameResolver.h"

#define LOG_TAG "DamzSkinAnimation"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, __VA_ARGS__)
#define LOGW(...) __android_log_print(ANDROID_LOG_WARN, LOG_TAG, __VA_ARGS__)

MYMOD(net.damz.skinanimation64, DamzSkinAnimation, 0.1.1, DamzMods)

static SkinNameResolver g_skinResolver;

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
        LOGW("AML interface unavailable; plugin bootstrap aborted");
        return;
    }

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
    // AML 1.4 external mods live at <Android data root>/mods, not under /files.
    AddPathIfValid(aml->GetAndroidDataRootPath(), "mods", "AML external mods");
    // Android Mod Loader commonly stores streamed assets under files/modloader.
    // This is discovery only; it does not register loose IFP files with GTA streaming.
    AddPathIfValid(aml->GetAndroidDataPath(), "modloader", "Android Mod Loader files");
    // GetInternalModsPath() already returns the internal mods root.
    AddPathIfValid(aml->GetInternalModsPath(), nullptr, "AML internal mods");

    LOGI("Bootstrap ready. Resolver initialized; live skin detection and IFP registration are not enabled yet.");
}
