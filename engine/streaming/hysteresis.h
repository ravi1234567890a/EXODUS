#pragma once
#include "core/types.h"

namespace exo::streaming {

// Separate load and unload distances, so that standing on a boundary does not load and unload the same content over
// and over. One band per scenery range: near, middle and far.
struct HysteresisBand {
    f64 enter = 0.0; // metres: wanted at or inside this distance
    f64 exit = 0.0;  // metres: stays wanted up to this distance; at least `enter`

    [[nodiscard]] constexpr bool wanted(bool wasWanted, f64 distance) const {
        return distance <= (wasWanted ? exit : enter);
    }
};

} // namespace exo::streaming
