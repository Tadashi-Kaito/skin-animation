#include "IFPInspector.h"
#include "IFPBlockRewriter.h"

#include <cassert>
#include <cstdio>
#include <fstream>
#include <string>
#include <vector>
#include <unistd.h>

static void Put32(std::vector<unsigned char>& out, unsigned int value) {
    out.push_back(static_cast<unsigned char>(value));
    out.push_back(static_cast<unsigned char>(value >> 8));
    out.push_back(static_cast<unsigned char>(value >> 16));
    out.push_back(static_cast<unsigned char>(value >> 24));
}
static void PutName(std::vector<unsigned char>& out, const std::string& name,
                    size_t width) {
    assert(!name.empty() && name.size() < width);
    out.insert(out.end(), name.begin(), name.end());
    out.resize(out.size() + width - name.size(), 0);
}
static void Write(const std::string& path, const std::vector<unsigned char>& bytes) {
    std::ofstream file(path, std::ios::binary);
    assert(file.good());
    file.write(reinterpret_cast<const char*>(bytes.data()), bytes.size());
    assert(file.good());
}
int main() {
    char temp[] = "/tmp/damz_ifp_inspector_XXXXXX";
    char* dir = mkdtemp(temp);
    assert(dir != nullptr);
    const std::string base(dir);
    const std::string anp2 = base + "/bfyst.ifp";
    const std::string anp3 = base + "/cj.ifp";
    const std::string legacy = base + "/legacy.ifp";
    const std::string broken = base + "/broken.ifp";
    const std::string renamed = base + "/wfyri-isolated.ifp";
    const std::string renamedAnp2 = base + "/bfyst-isolated.ifp";

    std::vector<unsigned char> modern{'A','N','P','2'};
    Put32(modern, 0);
    PutName(modern, "BFYST", 24);
    Put32(modern, 17);
    Write(anp2, modern);

    IFPMetadata meta;
    std::string error;
    assert(InspectIFPHeader(anp2, meta, &error));
    assert(meta.format == "ANP2");
    assert(meta.blockName == "BFYST");
    assert(meta.animationCount == 17);
    assert(RewriteANP23BlockName(anp2, renamedAnp2, "BFYST_CUSTOM", &error));
    IFPMetadata renamedAnp2Meta;
    assert(InspectIFPHeader(renamedAnp2, renamedAnp2Meta, &error));
    assert(renamedAnp2Meta.blockName == "BFYST_CUSTOM");
    assert(renamedAnp2Meta.animationCount == 17);

    // One ANP3 animation with one compressed-rotation node and two keys.
    std::vector<unsigned char> modern3{'A','N','P','3'};
    Put32(modern3, 0);
    PutName(modern3, "ped", 24);
    Put32(modern3, 2);
    PutName(modern3, "walk", 24);
    Put32(modern3, 1);
    Put32(modern3, 20);
    Put32(modern3, 1);
    PutName(modern3, "Root", 24);
    Put32(modern3, 3);
    Put32(modern3, 2);
    Put32(modern3, 0);
    modern3.resize(modern3.size() + 20, 0);

    // Header compression bit is retained for allocation metadata; the first
    // node overrides the effective hierarchy flag. Each node type still
    // determines its own keyframe record layout.
    PutName(modern3, "mixed", 24);
    Put32(modern3, 2);
    Put32(modern3, 30);
    Put32(modern3, 1); // Header says compressed despite an uncompressed first node.
    PutName(modern3, "Root", 24);
    Put32(modern3, 1);
    Put32(modern3, 1);
    Put32(modern3, 0);
    modern3.resize(modern3.size() + 20, 0);
    PutName(modern3, "Spine", 24);
    Put32(modern3, 3);
    Put32(modern3, 1);
    Put32(modern3, 1);
    modern3.resize(modern3.size() + 10, 0);
    Write(anp3, modern3);
    assert(InspectIFPHeader(anp3, meta, &error));
    assert(meta.format == "ANP3");
    assert(meta.blockName == "ped");
    assert(meta.animationCount == 2);

    std::vector<IFPAnimationInfo> animations;
    uint32_t trailing = 99;
    assert(InspectANP3Animations(anp3, animations, &trailing, &error));
    assert(animations.size() == 2);
    assert(animations[0].name == "walk");
    assert(animations[0].nodeCount == 1);
    assert(animations[0].keyframeCount == 2);
    assert(animations[0].keyframeBytes == 20);
    assert(animations[0].compressed);
    assert(animations[0].allocationCompressedFlag);
    assert(animations[0].nodeNames.size() == 1);
    assert(animations[0].nodeNames[0] == "Root");
    assert(animations[0].nodes.size() == 1);
    assert(animations[0].nodes[0].type == 3);
    assert(animations[0].nodes[0].keyframeCount == 2);
    assert(animations[0].nodes[0].boneTag == 0);
    assert(trailing == 0);
    assert(animations[1].name == "mixed");
    assert(animations[1].nodeCount == 2);
    assert(animations[1].keyframeCount == 2);
    assert(animations[1].keyframeBytes == 30);
    assert(!animations[1].compressed); // First node overrides the header flag.
    assert(animations[1].allocationCompressedFlag); // Header flag is preserved separately.
    assert(animations[1].nodes.size() == 2);
    assert(animations[1].nodes[0].type == 1);
    assert(animations[1].nodes[1].type == 3);

    // A per-skin IFP can carry the shared internal block name "ped".
    // Create a separate copy with a unique block name; never edit the source.
    assert(RewriteANP23BlockName(anp3, renamed, "WFYRI", &error));
    IFPMetadata renamedMeta;
    assert(InspectIFPHeader(renamed, renamedMeta, &error));
    assert(renamedMeta.format == "ANP3");
    assert(renamedMeta.blockName == "WFYRI");
    assert(renamedMeta.animationCount == 2);
    std::vector<IFPAnimationInfo> renamedAnimations;
    assert(InspectANP3Animations(renamed, renamedAnimations, nullptr, &error));
    assert(renamedAnimations.size() == 2);
    assert(InspectIFPHeader(anp3, meta, &error));
    assert(meta.blockName == "ped");
    assert(!RewriteANP23BlockName(anp3, base + "/invalid.ifp", "BAD/NAME", &error));
    assert(!RewriteANP23BlockName(anp3, base + "/too-long.ifp", "1234567890ABCDEF", &error));
    assert(!RewriteANP23BlockName(anp3, anp3, "WFYRI", &error));

    std::vector<unsigned char> old{'A','N','P','K'};
    Put32(old, 0);
    old.insert(old.end(), {'I','N','F','O'});
    Put32(old, 6);
    Put32(old, 3);
    old.insert(old.end(), {'p','e','d',0});
    old.resize(old.size() + 2, 0);
    Write(legacy, old);
    assert(InspectIFPHeader(legacy, meta, &error));
    assert(meta.format == "ANPK/INFO");
    assert(meta.blockName == "ped");
    assert(meta.animationCount == 3);

    Write(broken, std::vector<unsigned char>{'A','N','P','2',0,0});
    assert(!InspectIFPHeader(broken, meta, &error));
    assert(!error.empty());
    assert(!InspectIFPHeader(base + "/missing.ifp", meta, &error));
    assert(!RewriteANP23BlockName(legacy, base + "/legacy-copy.ifp", "WFYRI", &error));

    std::remove(anp2.c_str());
    std::remove(anp3.c_str());
    std::remove(legacy.c_str());
    std::remove(broken.c_str());
    std::remove(renamed.c_str());
    std::remove(renamedAnp2.c_str());
    rmdir(base.c_str());
    std::puts("IFPInspector tests passed");
    return 0;
}
