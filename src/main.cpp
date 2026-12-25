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

ON_MOD_LOAD() {
    if (!aml) {
        LOGW("AML interface unavailable; plugin bootstrap aborted");
        return;
    }

    // Safe symbol-availability probe only: do not call or hook the result here.
    const uintptr_t gameLib = aml->GetLib("libGTASA.so");
    if (!gameLib) {
        LOGW("libGTASA.so handle is not available; live player detection remains disabled");
    } else {
        const uintptr_t findPlayerPedSym = aml->GetSym(gameLib, "_Z13FindPlayerPedi");
        if (findPlayerPedSym) {
            LOGI("FindPlayerPed(int) dynamic symbol resolved at %p; runtime call is not enabled",
                 reinterpret_cast<void*>(findPlayerPedSym));
        } else {
            LOGW("FindPlayerPed(int) is not exported in the dynamic symbol table; no guessed offset will be used");
        }
    }

    g_skinResolver.ClearRoots();
    g_skinResolver.SetRecursive(true);

    AddPathIfValid(aml->GetConfigPath(), "DamzMods/SkinAnimation/Animations", "AML config");
    // AML 1.4 GetAndroidDataPath() points inside /files. The external mod
    // directory is a sibling of /files and must be based on GetAndroidDataRootPath().
    AddPathIfValid(aml->GetAndroidDataRootPath(), "mods", "AML external mods");
    // GetInternalModsPath() already returns the internal mod root; do not
    // append an assumed ModLoader subdirectory.
    AddPathIfValid(aml->GetInternalModsPath(), nullptr, "AML internal mods");

    LOGI("Bootstrap ready. Resolver initialized; live skin detection and IFP registration are not enabled yet.");
}
