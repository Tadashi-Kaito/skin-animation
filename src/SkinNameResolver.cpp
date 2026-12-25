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
        if (!S_ISREG(st.st_mode)) continue;

        const auto dot = name.find_last_of('.');
        if (dot == std::string::npos) continue;
        if (Upper(name.substr(dot)) == ".IFP" &&
            Upper(name.substr(0, dot)) == wanted) {
            matches.push_back(fullPath);
        }
    }
    closedir(dir);
}
}

void SkinNameResolver::SetRoot(const std::string& root) { m_root = root; }
void SkinNameResolver::SetRecursive(bool enabled) { m_recursive = enabled; }

std::vector<std::string> SkinNameResolver::FindMatchingIFPs(const std::string& modelName) const {
    std::vector<std::string> matches;
    if (m_root.empty() || modelName.empty() || !IsDirectory(m_root)) return matches;

    ScanDirectory(m_root, Upper(modelName), m_recursive, 0, matches);
    std::sort(matches.begin(), matches.end());
    return matches;
}

std::string SkinNameResolver::ResolveIFP(const std::string& modelName) const {
    const auto matches = FindMatchingIFPs(modelName);
    return matches.empty() ? std::string() : matches.front();
}
