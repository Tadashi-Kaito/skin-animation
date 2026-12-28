#include "SkinNameResolver.h"

#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <string>
#include <sys/stat.h>
#include <unistd.h>

static void MakeDir(const std::string& path) {
    assert(mkdir(path.c_str(), 0700) == 0);
}
static void Touch(const std::string& path) {
    std::ofstream file(path);
    assert(file.good());
    file << "test";
}
static bool Contains(const std::vector<std::string>& values, const std::string& value) {
    for (const auto& item : values) if (item == value) return true;
    return false;
}

int main() {
    char temp[] = "/tmp/damz_ifp_test_XXXXXX";
    char* base = mkdtemp(temp);
    assert(base != nullptr);
    const std::string root(base);
    const std::string nested = root + "/nested";
    MakeDir(nested);

    Touch(root + "/BFYST.ifp");
    Touch(nested + "/bfyst.IFP");
    Touch(root + "/BFYST_backup.ifp");
    Touch(root + "/OTHER.ifp");
    assert(symlink((root + "/BFYST.ifp").c_str(), (root + "/linked.ifp").c_str()) == 0);

    SkinNameResolver resolver;
    resolver.SetRoot(root);
    resolver.SetRecursive(false);
    auto shallow = resolver.FindMatchingIFPs("bfyst");
    assert(shallow.size() == 1);
    assert(shallow.front() == root + "/BFYST.ifp");

    resolver.SetRecursive(true);
    auto all = resolver.FindMatchingIFPs("BFYST");
    assert(all.size() == 2);
    assert(all[0] == root + "/BFYST.ifp");
    assert(all[1] == nested + "/bfyst.IFP");
    assert(resolver.ResolveIFP("bfyst") == all.front());
    assert(resolver.FindMatchingIFPs("BFYST_backup").size() == 1);
    assert(resolver.FindMatchingIFPs("").empty());

    const std::string second = root + "/second";
    MakeDir(second);
    Touch(second + "/CJ.ifp");
    Touch(second + "/BFYST.ifp");
    resolver.AddRoot(second);
    assert(resolver.FindMatchingIFPs("CJ").size() == 1);
    auto prioritized = resolver.FindMatchingIFPs("BFYST");
    assert(prioritized.size() == 3);
    assert(prioritized[0] == root + "/BFYST.ifp");
    assert(prioritized[1] == nested + "/bfyst.IFP");
    assert(prioritized[2] == second + "/BFYST.ifp");
    assert(resolver.ResolveIFP("BFYST") == root + "/BFYST.ifp");

    // Package-aware folders: loose sfypro.ifp remains valid, while all other
    // IFPs inside SFYPRO/ are exclusive to SFYPRO and never match another skin.
    const std::string packages = root + "/packages";
    const std::string sfypro = packages + "/SFYPRO";
    const std::string sfyNested = sfypro + "/extra";
    const std::string wfyri = packages + "/WFYRI";
    MakeDir(packages);
    MakeDir(sfypro);
    MakeDir(sfyNested);
    MakeDir(wfyri);
    Touch(packages + "/sfypro.ifp");
    Touch(sfypro + "/bikes.ifp");
    Touch(sfyNested + "/bikeh.ifp");
    Touch(wfyri + "/wfyri.ifp");
    resolver.ClearRoots();
    resolver.AddPackageRoot(packages);

    const auto sfyproFiles = resolver.FindMatchingIFPs("sfypro");
    assert(sfyproFiles.size() == 3);
    assert(Contains(sfyproFiles, packages + "/sfypro.ifp"));
    assert(Contains(sfyproFiles, sfypro + "/bikes.ifp"));
    assert(Contains(sfyproFiles, sfyNested + "/bikeh.ifp"));

    const auto wfyriFiles = resolver.FindMatchingIFPs("WFYRI");
    assert(wfyriFiles.size() == 1);
    assert(wfyriFiles.front() == wfyri + "/wfyri.ifp");
    assert(!Contains(wfyriFiles, sfypro + "/bikes.ifp"));
    assert(resolver.FindMatchingIFPs("BIKES").empty());
    assert(resolver.FindMatchingIFPs("OTHER").empty());

    resolver.ClearRoots();
    assert(resolver.FindMatchingIFPs("BFYST").empty());

    std::remove((root + "/BFYST.ifp").c_str());
    std::remove((nested + "/bfyst.IFP").c_str());
    std::remove((root + "/BFYST_backup.ifp").c_str());
    std::remove((root + "/OTHER.ifp").c_str());
    std::remove((root + "/linked.ifp").c_str());
    std::remove((second + "/CJ.ifp").c_str());
    std::remove((second + "/BFYST.ifp").c_str());
    std::remove((packages + "/sfypro.ifp").c_str());
    std::remove((sfypro + "/bikes.ifp").c_str());
    std::remove((sfyNested + "/bikeh.ifp").c_str());
    std::remove((wfyri + "/wfyri.ifp").c_str());
    rmdir(nested.c_str());
    rmdir(second.c_str());
    rmdir(sfyNested.c_str());
    rmdir(sfypro.c_str());
    rmdir(wfyri.c_str());
    rmdir(packages.c_str());
    rmdir(root.c_str());
    std::puts("SkinNameResolver tests passed");
    return 0;
}
