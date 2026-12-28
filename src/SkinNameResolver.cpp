#include "SkinNameResolver.h"

#include <algorithm>
#include <cctype>
#include <dirent.h>
#include <sys/stat.h>

namespace {
std::string Upper(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(),
        [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
    return value;
}

bool IsDirectory(const std::string& path) {
    struct stat st{};
    return stat(path.c_str(), &st) == 0 && S_ISDIR(st.st_mode);
}

bool IsIFPName(const std::string& name) {
    const auto dot = name.find_last_of('.');
    return dot != std::string::npos && Upper(name.substr(dot)) == ".IFP";
}

bool IsWantedModelFile(const std::string& name, const std::string& wanted) {
    const auto dot = name.find_last_of('.');
    return dot != std::string::npos &&
        Upper(name.substr(dot)) == ".IFP" &&
        Upper(name.substr(0, dot)) == wanted;
}

void ScanDirectory(const std::string& directory, const std::string& wanted,
                   bool recursive, unsigned int depth,
                   std::vector<std::string>& matches) {
    if (depth > 8) return;
    DIR* dir = opendir(directory.c_str());
    if (!dir) return;

    while (dirent* entry = readdir(dir)) {
        const std::string name = entry->d_name;
        if (name == "." || name == "..") continue;
        const std::string fullPath = directory + "/" + name;

        struct stat st{};
        if (lstat(fullPath.c_str(), &st) != 0) continue;
        if (S_ISDIR(st.st_mode)) {
            if (recursive) ScanDirectory(fullPath, wanted, recursive, depth + 1, matches);
            continue;
        }
        if (!S_ISREG(st.st_mode) || !IsIFPName(name)) continue;
        if (wanted.empty() || IsWantedModelFile(name, wanted))
            matches.push_back(fullPath);
    }
    closedir(dir);
}

void ScanSkinPackageRoot(const std::string& root, const std::string& wanted,
                         bool recursive, std::vector<std::string>& matches) {
    DIR* dir = opendir(root.c_str());
    if (!dir) return;

    std::vector<std::string> looseMatches;
    std::vector<std::string> packageDirectories;
    while (dirent* entry = readdir(dir)) {
        const std::string name = entry->d_name;
        if (name == "." || name == "..") continue;
        const std::string fullPath = root + "/" + name;

        struct stat st{};
        if (lstat(fullPath.c_str(), &st) != 0) continue;
        if (S_ISDIR(st.st_mode)) {
            if (Upper(name) == wanted) packageDirectories.push_back(fullPath);
        } else if (S_ISREG(st.st_mode) && IsWantedModelFile(name, wanted)) {
            // Legacy loose profile: Animations/sfypro.ifp.
            looseMatches.push_back(fullPath);
        }
    }
    closedir(dir);

    std::sort(looseMatches.begin(), looseMatches.end());
    std::sort(packageDirectories.begin(), packageDirectories.end());
    std::vector<std::string> packageMatches;
    for (const std::string& packageDirectory : packageDirectories) {
        // Every IFP beneath Animations/<MODEL>/ belongs only to that model.
        ScanDirectory(packageDirectory, std::string(), recursive, 0, packageMatches);
    }
    std::sort(packageMatches.begin(), packageMatches.end());

    // Load the loose model-named IFP first, followed by stable package-file order.
    matches.insert(matches.end(), looseMatches.begin(), looseMatches.end());
    matches.insert(matches.end(), packageMatches.begin(), packageMatches.end());
}
}

void SkinNameResolver::SetRoot(const std::string& root) {
    ClearRoots();
    AddRoot(root);
}

void SkinNameResolver::AddRoot(const std::string& root) {
    if (root.empty()) return;
    for (auto& existing : m_roots) {
        if (existing.path == root) return;
    }
    m_roots.push_back({root, false});
}

void SkinNameResolver::AddPackageRoot(const std::string& root) {
    if (root.empty()) return;
    for (auto& existing : m_roots) {
        if (existing.path == root) {
            existing.skinPackages = true;
            return;
        }
    }
    m_roots.push_back({root, true});
}

void SkinNameResolver::ClearRoots() { m_roots.clear(); }
void SkinNameResolver::SetRecursive(bool enabled) { m_recursive = enabled; }

std::vector<std::string> SkinNameResolver::FindMatchingIFPs(const std::string& modelName) const {
    std::vector<std::string> matches;
    if (modelName.empty()) return matches;

    const std::string wanted = Upper(modelName);
    // Root insertion order is priority order. Sort only within each root so
    // duplicate paths from lower-priority roots cannot override earlier roots.
    for (const SearchRoot& root : m_roots) {
        if (!IsDirectory(root.path)) continue;
        std::vector<std::string> rootMatches;
        if (root.skinPackages)
            ScanSkinPackageRoot(root.path, wanted, m_recursive, rootMatches);
        else
            ScanDirectory(root.path, wanted, m_recursive, 0, rootMatches);
        if (!root.skinPackages) std::sort(rootMatches.begin(), rootMatches.end());
        for (const std::string& path : rootMatches) {
            if (std::find(matches.begin(), matches.end(), path) == matches.end())
                matches.push_back(path);
        }
    }
    return matches;
}

std::string SkinNameResolver::ResolveIFP(const std::string& modelName) const {
    const auto matches = FindMatchingIFPs(modelName);
    return matches.empty() ? std::string() : matches.front();
}

std::vector<std::string> SkinNameResolver::FindAllIFPs() const {
    std::vector<std::string> matches;
    for (const SearchRoot& root : m_roots) {
        if (!IsDirectory(root.path)) continue;
        std::vector<std::string> rootMatches;
        ScanDirectory(root.path, std::string(), m_recursive, 0, rootMatches);
        std::sort(rootMatches.begin(), rootMatches.end());
        for (const std::string& path : rootMatches) {
            if (std::find(matches.begin(), matches.end(), path) == matches.end())
                matches.push_back(path);
        }
    }
    return matches;
}
