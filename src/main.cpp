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

    g_skinResolver.ClearRoots();
    g_skinResolver.SetRecursive(true);

    // Dedicated DamzMods animation directory.
    AddPathIfValid(aml->GetConfigPath(), "DamzMods/SkinAnimation/Animations", "AML config");

    // Optional ModLoader-compatible discovery roots. Exact IFP filename matching
    // is used; the resolver does not assume an internal animation block name.
    AddPathIfValid(aml->GetAndroidDataPath(), "ModLoader", "Android data/ModLoader");
    AddPathIfValid(aml->GetInternalModsPath(), "ModLoader", "AML internal ModLoader");

    LOGI("Bootstrap ready. Search roots=%zu. Live skin detection and IFP registration are not enabled yet.",
         g_skinResolver.FindMatchingIFPs("__DAMZ_BOOTSTRAP_PROBE__").size());
}
