#pragma once

#include <string>

// Creates an isolated ANP2/ANP3 copy with a new 24-byte internal block name.
// The source file is never modified. Names are restricted to ASCII letters,
// digits and underscore and must fit in the game's 24-byte field.
bool RewriteANP23BlockName(const std::string& inputPath,
                           const std::string& outputPath,
                           const std::string& newBlockName,
                           std::string* error = nullptr);
