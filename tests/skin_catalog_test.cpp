#include "SkinCatalog.h"

#include <cstdio>
#include <string>
#include <unordered_set>
#include <vector>

int main() {
    const auto& catalog = damz::ui::GetSkinCatalog();
    if (catalog.size() != 311) {
        std::fprintf(stderr, "Expected 311 GTA SA skins, got %zu\n", catalog.size());
        return 1;
    }

    bool seen[312] = {};
    std::unordered_set<std::string> modelNames;
    for (const auto& skin : catalog) {
        if (skin.id < 0 || skin.id > 311 || skin.id == 74 || skin.model.empty()) {
            std::fprintf(stderr, "Invalid skin entry: id=%d model=%s\n", skin.id, skin.model.c_str());
            return 2;
        }
        if (seen[skin.id]) {
            std::fprintf(stderr, "Duplicate skin ID: %d\n", skin.id);
            return 3;
        }
        seen[skin.id] = true;
        if (!modelNames.insert(skin.model).second) {
            std::fprintf(stderr, "Duplicate skin model: %s\n", skin.model.c_str());
            return 4;
        }
    }

    for (int id = 0; id <= 311; ++id) {
        if (id == 74) continue;
        if (!seen[id]) {
            std::fprintf(stderr, "Missing skin ID: %d\n", id);
            return 5;
        }
    }

    const auto has = [&](int id, const char* model) {
        for (const auto& skin : catalog)
            if (skin.id == id) return skin.model == model;
        return false;
    };
    if (!has(0, "cj") || !has(91, "wfyri") || !has(265, "tenpen") ||
        !has(311, "dsherna")) {
        std::fprintf(stderr, "Known model mapping regression\n");
        return 6;
    }

    std::puts("Skin catalogue test passed: 311 unique IDs and model names.");
    return 0;
}
