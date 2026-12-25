#include "IFPInspector.h"

#include <array>
#include <fstream>
#include <limits>

namespace {
constexpr uint32_t kMaxAnimations = 2500;
constexpr uint32_t kMaxInfoBytes = 256;
constexpr uint32_t kMaxNodesPerAnimation = 128;
constexpr uint32_t kMaxKeysPerNode = 32767; // Native sequence stores this count in int16.
constexpr uint64_t kMaxFileBytes = 64ull * 1024ull * 1024ull;
constexpr size_t kNameBytes = 24;

bool ReadExact(std::ifstream& file, char* output, std::streamsize size) {
    file.read(output, size);
    return file.gcount() == size;
}

uint32_t ReadLE32(const unsigned char* p) {
    return static_cast<uint32_t>(p[0]) |
           (static_cast<uint32_t>(p[1]) << 8) |
           (static_cast<uint32_t>(p[2]) << 16) |
           (static_cast<uint32_t>(p[3]) << 24);
}

uint32_t RoundTo4(uint32_t value) {
    return (value + 3u) & ~3u;
}

bool DecodeName(const unsigned char* bytes, size_t length, std::string& name) {
    size_t end = 0;
    while (end < length && bytes[end] != 0) ++end;
    if (end == 0 || end == length) return false;
    name.assign(reinterpret_cast<const char*>(bytes), end);
    for (unsigned char c : name) {
        if (c < 0x20 || c > 0x7e) return false;
    }
    return true;
}

bool ReadName24(std::ifstream& file, std::string& name) {
    std::array<unsigned char, kNameBytes> bytes{};
    return ReadExact(file, reinterpret_cast<char*>(bytes.data()), bytes.size()) &&
           DecodeName(bytes.data(), bytes.size(), name);
}

bool Fail(std::string* error, const char* message) {
    if (error) *error = message;
    return false;
}

uint32_t KeyFrameSize(uint32_t type) {
    // GTA SA ANP3: ROT, ROT+translation, compressed ROT,
    // compressed ROT+translation. Sizes follow the game structures.
    switch (type) {
        case 1: return 20;
        case 2: return 32;
        case 3: return 10;
        case 4: return 16;
        default: return 0;
    }
}
}

bool InspectIFPHeader(const std::string& path, IFPMetadata& metadata,
                      std::string* error) {
    metadata = {};
    if (error) error->clear();

    std::ifstream file(path, std::ios::binary);
    if (!file) return Fail(error, "cannot open IFP file");

    std::array<unsigned char, 8> header{};
    if (!ReadExact(file, reinterpret_cast<char*>(header.data()), header.size()))
        return Fail(error, "truncated IFP header");

    const std::string tag(reinterpret_cast<const char*>(header.data()), 4);
    if (tag == "ANP2" || tag == "ANP3") {
        std::array<unsigned char, kNameBytes> name{};
        std::array<unsigned char, 4> count{};
        if (!ReadExact(file, reinterpret_cast<char*>(name.data()), name.size()) ||
            !ReadExact(file, reinterpret_cast<char*>(count.data()), count.size()))
            return Fail(error, "truncated ANP2/ANP3 header");
        if (!DecodeName(name.data(), name.size(), metadata.blockName))
            return Fail(error, "invalid animation block name");
        metadata.animationCount = ReadLE32(count.data());
        if (metadata.animationCount == 0 || metadata.animationCount > kMaxAnimations)
            return Fail(error, "animation count outside supported header range");
        metadata.format = tag;
        return true;
    }

    if (tag != "ANPK") return Fail(error, "unknown IFP container tag");

    std::array<unsigned char, 8> infoHeader{};
    if (!ReadExact(file, reinterpret_cast<char*>(infoHeader.data()), infoHeader.size()))
        return Fail(error, "missing legacy INFO chunk");
    if (std::string(reinterpret_cast<char*>(infoHeader.data()), 4) != "INFO")
        return Fail(error, "legacy IFP does not begin with INFO chunk");

    const uint32_t infoSize = ReadLE32(infoHeader.data() + 4);
    const uint32_t paddedInfoSize = RoundTo4(infoSize);
    if (infoSize < 5 || paddedInfoSize > kMaxInfoBytes)
        return Fail(error, "invalid legacy INFO chunk size");

    std::array<unsigned char, kMaxInfoBytes> info{};
    if (!ReadExact(file, reinterpret_cast<char*>(info.data()), paddedInfoSize))
        return Fail(error, "truncated legacy INFO chunk");

    metadata.animationCount = ReadLE32(info.data());
    if (metadata.animationCount == 0 || metadata.animationCount > kMaxAnimations)
        return Fail(error, "animation count outside supported header range");
    if (!DecodeName(info.data() + 4, paddedInfoSize - 4, metadata.blockName))
        return Fail(error, "invalid legacy animation block name");
    metadata.format = "ANPK/INFO";
    return true;
}

bool InspectANP3Animations(const std::string& path,
                           std::vector<IFPAnimationInfo>& animations,
                           uint32_t* trailingBytes,
                           std::string* error) {
    animations.clear();
    if (trailingBytes) *trailingBytes = 0;
    if (error) error->clear();

    IFPMetadata metadata;
    if (!InspectIFPHeader(path, metadata, error)) return false;
    if (metadata.format != "ANP3")
        return Fail(error, "detailed inventory currently supports ANP3 only");

    std::ifstream file(path, std::ios::binary);
    if (!file) return Fail(error, "cannot reopen IFP file");
    file.seekg(0, std::ios::end);
    const std::streamoff end = file.tellg();
    if (end < 0 || static_cast<uint64_t>(end) > kMaxFileBytes)
        return Fail(error, "IFP file size outside inspection limit");
    const uint64_t fileSize = static_cast<uint64_t>(end);

    // ANP3: 8-byte IFF header + 24-byte block name + 4-byte count.
    file.seekg(36, std::ios::beg);
    if (!file) return Fail(error, "cannot seek to ANP3 records");

    animations.reserve(metadata.animationCount);
    for (uint32_t i = 0; i < metadata.animationCount; ++i) {
        IFPAnimationInfo animation;
        if (!ReadName24(file, animation.name))
            return Fail(error, "truncated or invalid ANP3 animation name");

        std::array<unsigned char, 12> animHeader{};
        if (!ReadExact(file, reinterpret_cast<char*>(animHeader.data()), animHeader.size()))
            return Fail(error, "truncated ANP3 animation header");
        animation.nodeCount = ReadLE32(animHeader.data());
        const uint32_t allocationBytes = ReadLE32(animHeader.data() + 4);
        const uint32_t animationFlags = ReadLE32(animHeader.data() + 8);
        if (animation.nodeCount == 0 || animation.nodeCount > kMaxNodesPerAnimation)
            return Fail(error, "ANP3 node count outside inspection limit");
        animation.compressed = (animationFlags & 1u) != 0;
        animation.allocationCompressedFlag = animation.compressed;

        uint64_t consumedKeyBytes = 0;
        animation.nodeNames.reserve(animation.nodeCount);
        animation.nodes.reserve(animation.nodeCount);
        for (uint32_t node = 0; node < animation.nodeCount; ++node) {
            std::string nodeName;
            if (!ReadName24(file, nodeName))
                return Fail(error, "truncated or invalid ANP3 node name");

            std::array<unsigned char, 12> nodeHeader{};
            if (!ReadExact(file, reinterpret_cast<char*>(nodeHeader.data()), nodeHeader.size()))
                return Fail(error, "truncated ANP3 node header");
            const uint32_t type = ReadLE32(nodeHeader.data());
            const uint32_t keyCount = ReadLE32(nodeHeader.data() + 4);
            const int32_t boneTag = static_cast<int32_t>(ReadLE32(nodeHeader.data() + 8));
            const uint32_t frameBytes = KeyFrameSize(type);
            if (!frameBytes)
                return Fail(error, "unsupported ANP3 keyframe type");
            if (keyCount == 0 || keyCount > kMaxKeysPerNode)
                return Fail(error, "ANP3 keyframe count exceeds native int16 limit");
            if (node == 0)
                animation.compressed = (type == 3 || type == 4);

            // The native ANP3 loader first reads the header flag, then overrides
            // hierarchy compression from the FIRST node's keyframe type.
            // Each node still selects its own frame layout independently.

            const uint64_t bytes = static_cast<uint64_t>(keyCount) * frameBytes;
            if (bytes > fileSize || consumedKeyBytes + bytes > allocationBytes)
                return Fail(error, "ANP3 keyframe allocation size is inconsistent");
            const std::streamoff current = file.tellg();
            if (current < 0 || static_cast<uint64_t>(current) + bytes > fileSize)
                return Fail(error, "truncated ANP3 keyframe data");
            file.seekg(static_cast<std::streamoff>(bytes), std::ios::cur);
            if (!file) return Fail(error, "failed to skip ANP3 keyframe data");

            consumedKeyBytes += bytes;
            animation.keyframeCount += keyCount;
            animation.nodeNames.push_back(nodeName);
            animation.nodes.push_back({nodeName, type, keyCount, boneTag});
        }

        if (consumedKeyBytes != allocationBytes)
            return Fail(error, "ANP3 animation allocation byte count mismatch");
        animation.keyframeBytes = allocationBytes;
        animations.push_back(std::move(animation));
    }

    const std::streamoff parsedEnd = file.tellg();
    if (parsedEnd < 0 || static_cast<uint64_t>(parsedEnd) > fileSize)
        return Fail(error, "invalid ANP3 parsed end offset");
    if (trailingBytes)
        *trailingBytes = static_cast<uint32_t>(fileSize - static_cast<uint64_t>(parsedEnd));
    return true;
}
