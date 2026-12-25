#pragma once

#include <cstdint>
#include <string>

struct IFPMetadata {
    std::string format;
    std::string blockName;
    uint32_t animationCount = 0;
};

// Reads only the IFP container header/INFO block. It does not load animations
// into GTA SA or prove that the file is compatible with a particular ped.
bool InspectIFPHeader(const std::string& path, IFPMetadata& metadata,
                      std::string* error = nullptr);
