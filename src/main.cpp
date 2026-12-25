#include <mod/amlmod.h>
#include <android/log.h>
#include <string>
#include "SkinNameResolver.h"
#define LOG_TAG "DamzSkinAnimation"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO,LOG_TAG,__VA_ARGS__)
MYMOD(net.damz.skinanimation64, DamzSkinAnimation, 0.1.0, DamzMods)
static SkinNameResolver g_skinResolver;
ON_MOD_LOAD() {
    aml = (IAML*)GetInterface("AMLInterface");
    if (!aml) {
        __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, "AML interface unavailable");
        return;
    }
    const char* configPath = aml->GetConfigPath();
    if (configPath && *configPath) {
        g_skinResolver.SetRoot(std::string(configPath) + "/DamzMods/SkinAnimation/Animations");
        g_skinResolver.SetRecursive(true);
    }
    LOGI("Stage 1 bootstrap loaded; resolver initialized. Runtime animation hooks are not active yet.");
}
