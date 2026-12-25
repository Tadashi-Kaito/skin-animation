#pragma once

#include <cstdint>
#include <string>
#include <vector>

struct IFPMetadata {
    std::string format;
    std::string blockName;
    uint32_t animationCount = 0;
};

struct IFPAnimationInfo {
    std::string name;
    uint32_t nodeCount = 0;
    uint32_t keyframeBytes = 0;
    std::vector<std::string> nodeNames;
};

// Reads only the IFP container header/INFO block.
bool InspectIFPHeader(const std::string& path, IFPMetadata& metadata,
                      std::string* error = nullptr);

// Performs a bounded structural walk of ANP3 animation/node records. This is
// metadata inspection only; it does not decode keyframes or load game objects.
bool InspectANP3Animations(const std::string& path,
                           std::vector<IFPAnimationInfo>& animations,
                           uint32_t* trailingBytes = nullptr,
                           std::string* error = nullptr);
