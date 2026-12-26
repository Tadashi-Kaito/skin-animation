#pragma once

#include <cstdint>
#include <string>

constexpr int32_t kMaxAnimBlocks = 180;
constexpr int32_t kMaxAnimHierarchies = 2500;

// Read-only capacity estimate for a new private IFP block. The game owns the
// pools; this helper never reserves, writes, or frees any game memory.
inline bool CanFitPrivateIFP(int32_t usedBlocks,
                             int32_t usedHierarchies,
                             uint32_t requestedHierarchies,
                             std::string* reason = nullptr) {
    if (reason) reason->clear();
    if (usedBlocks < 0 || usedBlocks > kMaxAnimBlocks ||
        usedHierarchies < 0 || usedHierarchies > kMaxAnimHierarchies) {
        if (reason) *reason = "animation-pool counters are outside documented bounds";
        return false;
    }
    if (requestedHierarchies == 0 || requestedHierarchies > static_cast<uint32_t>(kMaxAnimHierarchies)) {
        if (reason) *reason = "requested hierarchy count is outside supported bounds";
        return false;
    }
    if (usedBlocks >= kMaxAnimBlocks) {
        if (reason) *reason = "animation block pool has no free slot for a new private block";
        return false;
    }
    if (requestedHierarchies > static_cast<uint32_t>(kMaxAnimHierarchies - usedHierarchies)) {
        if (reason) *reason = "animation hierarchy pool does not have enough contiguous capacity";
        return false;
    }
    return true;
}
