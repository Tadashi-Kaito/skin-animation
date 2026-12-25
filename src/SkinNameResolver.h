#pragma once
#include <string>
#include <vector>

class SkinNameResolver {
public:
    void SetRoot(const std::string& root);
    void SetRecursive(bool enabled);
    std::string ResolveIFP(const std::string& modelName) const;
    std::vector<std::string> FindMatchingIFPs(const std::string& modelName) const;
private:
    std::string m_root;
    bool m_recursive = true;
};
