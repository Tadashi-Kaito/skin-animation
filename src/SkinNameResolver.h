#pragma once
#include <string>
#include <vector>

class SkinNameResolver {
public:
    void SetRoot(const std::string& root);
    void AddRoot(const std::string& root);
    // Package roots associate every IFP under a child folder named after a skin
    // with that skin, while preserving loose <model>.ifp files at the root.
    void AddPackageRoot(const std::string& root);
    void ClearRoots();
    void SetRecursive(bool enabled);
    std::string ResolveIFP(const std::string& modelName) const;
    std::vector<std::string> FindMatchingIFPs(const std::string& modelName) const;
    std::vector<std::string> FindAllIFPs() const;
private:
    struct SearchRoot {
        std::string path;
        bool skinPackages = false;
    };
    std::vector<SearchRoot> m_roots;
    bool m_recursive = true;
};
