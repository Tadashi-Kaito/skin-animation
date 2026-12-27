#pragma once
#include <string>
#include <vector>

class SkinNameResolver {
public:
    void SetRoot(const std::string& root);
    void AddRoot(const std::string& root);
    void ClearRoots();
    void SetRecursive(bool enabled);
    std::string ResolveIFP(const std::string& modelName) const;
    std::vector<std::string> FindMatchingIFPs(const std::string& modelName) const;
    std::vector<std::string> FindAllIFPs() const;
private:
    std::vector<std::string> m_roots;
    bool m_recursive = true;
};
