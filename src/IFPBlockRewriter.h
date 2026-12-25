#pragma once

#include <string>

// Creates an isolated ANP2/ANP3 copy with a new internal block name in the IFP's 24-byte field.
// The source file is never modified. Names are restricted to ASCII letters,
// digits and underscore and must fit in the game's 16-byte storage (15 characters plus NUL).
bool RewriteANP23BlockName(const std::string& inputPath,
                           const std::string& outputPath,
                           const std::string& newBlockName,
                           std::string* error = nullptr);
