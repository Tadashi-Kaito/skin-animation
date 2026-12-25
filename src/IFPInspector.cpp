#include "IFPInspector.h"

#include <array>
#include <fstream>

namespace {
constexpr uint32_t kMaxAnimations = 2500;
constexpr uint32_t kMaxInfoBytes = 256;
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

bool Fail(std::string* error, const char* message) {
    if (error) *error = message;
    return false;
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
    if (std::string(reinterpret_cast<const char*>(infoHeader.data()), 4) != "INFO")
        return Fail(error, "legacy IFP does not begin with INFO chunk");

    const uint32_t infoSize = ReadLE32(infoHeader.data() + 4);
    const uint32_t paddedInfoSize = RoundTo4(infoSize);
    if (infoSize < 5 || paddedInfoSize > kMaxInfoBytes)
        return Fail(error, "invalid legacy INFO chunk size");

    // GTA's ANPK reader rounds section payload lengths to a 4-byte boundary.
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
