#include "IFPBlockRewriter.h"

#include "IFPInspector.h"

#include <algorithm>
#include <array>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <fstream>
#include <string>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>

namespace {
constexpr size_t kBlockNameOffset = 8;
constexpr size_t kBlockNameBytes = 24;
constexpr uint64_t kMaxRewriterFileBytes = 64ull * 1024ull * 1024ull;

bool Fail(std::string* error, const char* message) {
    if (error) *error = message;
    return false;
}

bool ValidBlockName(const std::string& name) {
    if (name.empty() || name.size() >= kBlockNameBytes) return false;
    for (unsigned char c : name) {
        const bool alpha = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z');
        const bool digit = c >= '0' && c <= '9';
        if (!alpha && !digit && c != '_') return false;
    }
    return true;
}

bool SameFile(const std::string& a, const std::string& b) {
    struct stat sa{}, sb{};
    return stat(a.c_str(), &sa) == 0 && stat(b.c_str(), &sb) == 0 &&
           sa.st_dev == sb.st_dev && sa.st_ino == sb.st_ino;
}

bool WriteAll(int fd, const unsigned char* data, size_t size) {
    size_t written = 0;
    while (written < size) {
        const ssize_t count = write(fd, data + written, size - written);
        if (count < 0) {
            if (errno == EINTR) continue;
            return false;
        }
        if (count == 0) return false;
        written += static_cast<size_t>(count);
    }
    return true;
}
}

bool RewriteANP23BlockName(const std::string& inputPath,
                           const std::string& outputPath,
                           const std::string& newBlockName,
                           std::string* error) {
    if (error) error->clear();
    if (inputPath.empty() || outputPath.empty())
        return Fail(error, "input and output paths are required");
    if (inputPath == outputPath || SameFile(inputPath, outputPath))
        return Fail(error, "refusing to overwrite the source IFP");
    if (!ValidBlockName(newBlockName))
        return Fail(error, "block name must contain 1-23 ASCII letters, digits or underscores");

    IFPMetadata original;
    if (!InspectIFPHeader(inputPath, original, error)) return false;
    if (original.format != "ANP2" && original.format != "ANP3")
        return Fail(error, "block-name rewriting currently supports ANP2 and ANP3 only");

    std::ifstream input(inputPath, std::ios::binary);
    if (!input) return Fail(error, "cannot reopen source IFP");
    input.seekg(0, std::ios::end);
    const std::streamoff end = input.tellg();
    if (end < static_cast<std::streamoff>(kBlockNameOffset + kBlockNameBytes) ||
        static_cast<uint64_t>(end) > kMaxRewriterFileBytes)
        return Fail(error, "source IFP size outside rewrite limit");
    input.seekg(0, std::ios::beg);

    std::vector<unsigned char> bytes(static_cast<size_t>(end));
    input.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    if (!input || static_cast<size_t>(input.gcount()) != bytes.size())
        return Fail(error, "failed to read complete source IFP");

    const std::string tag(reinterpret_cast<const char*>(bytes.data()), 4);
    if (tag != original.format)
        return Fail(error, "IFP format changed while reading source");

    std::fill(bytes.begin() + kBlockNameOffset,
              bytes.begin() + kBlockNameOffset + kBlockNameBytes, 0);
    std::memcpy(bytes.data() + kBlockNameOffset, newBlockName.data(), newBlockName.size());

    const std::string tempPath = outputPath + ".tmp." + std::to_string(static_cast<long long>(getpid()));
    const int fd = open(tempPath.c_str(), O_CREAT | O_EXCL | O_WRONLY, 0600);
    if (fd < 0) return Fail(error, "cannot create temporary output file");

    const bool wrote = WriteAll(fd, bytes.data(), bytes.size());
    const bool synced = wrote && fsync(fd) == 0;
    const bool closed = close(fd) == 0;
    if (!wrote || !synced || !closed) {
        std::remove(tempPath.c_str());
        return Fail(error, "failed to write complete temporary IFP");
    }

    if (std::rename(tempPath.c_str(), outputPath.c_str()) != 0) {
        std::remove(tempPath.c_str());
        return Fail(error, "cannot atomically publish rewritten IFP");
    }

    IFPMetadata rewritten;
    if (!InspectIFPHeader(outputPath, rewritten, error) ||
        rewritten.format != original.format ||
        rewritten.blockName != newBlockName ||
        rewritten.animationCount != original.animationCount) {
        std::remove(outputPath.c_str());
        return Fail(error, "rewritten IFP failed post-write verification");
    }
    return true;
}
