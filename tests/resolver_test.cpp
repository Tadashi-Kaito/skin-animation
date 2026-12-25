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
    resolver.ClearRoots();
    assert(resolver.FindMatchingIFPs("BFYST").empty());

    std::remove((root + "/BFYST.ifp").c_str());
    std::remove((nested + "/bfyst.IFP").c_str());
    std::remove((root + "/BFYST_backup.ifp").c_str());
    std::remove((root + "/OTHER.ifp").c_str());
    std::remove((root + "/linked.ifp").c_str());
    std::remove((second + "/CJ.ifp").c_str());
    std::remove((second + "/BFYST.ifp").c_str());
    rmdir(nested.c_str());
    rmdir(second.c_str());
    rmdir(root.c_str());
    std::puts("SkinNameResolver tests passed");
    return 0;
}
