#include "AnimationPoolBudget.h"

#include <cassert>
#include <string>

int main() {
    std::string reason;
    assert(CanFitPrivateIFP(12, 900, 294, &reason));
    assert(reason.empty());

    assert(!CanFitPrivateIFP(180, 900, 1, &reason));
    assert(reason.find("block pool") != std::string::npos);

    assert(!CanFitPrivateIFP(179, 2300, 294, &reason));
    assert(reason.find("hierarchy pool") != std::string::npos);

    assert(CanFitPrivateIFP(179, 2206, 294, &reason));
    assert(!CanFitPrivateIFP(-1, 0, 1, &reason));
    assert(!CanFitPrivateIFP(0, 2501, 1, &reason));
    assert(!CanFitPrivateIFP(0, 0, 0, &reason));
    assert(!CanFitPrivateIFP(0, 0, 2501, &reason));
    return 0;
}
