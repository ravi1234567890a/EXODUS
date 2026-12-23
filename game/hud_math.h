#pragma once
// Where a place in the world shows on the screen, for the in-game display's markers. No window or drawing code.
#include "core/types.h"

#include <algorithm>
#include <cmath>

namespace exo::game {

struct ScreenPoint {
    f64 x = 0, y = 0;    // pixels from the top left
    bool inView = false; // false: clamped to the edge, on the side to turn towards
};

// `orientation` takes camera space (looking down -Z) to the frame `point` and `camera` are in. A point outside the
// screen, or behind the camera, is put `margin` pixels inside the edge.
inline ScreenPoint placeMarker(const dvec3& point, const dvec3& camera, const dquat& orientation, f64 verticalFov,
                               f64 width, f64 height, f64 margin) {
    const dvec3 local = glm::inverse(orientation) * (point - camera);
    const f64 focal = 0.5 * height / std::tan(0.5 * verticalFov);
    const f64 cx = 0.5 * width, cy = 0.5 * height;
    const f64 halfX = std::max(1.0, cx - margin), halfY = std::max(1.0, cy - margin);
    if (local.z < -1e-6) {
        const f64 x = local.x / -local.z * focal, y = -local.y / -local.z * focal;
        if (std::abs(x) <= halfX && std::abs(y) <= halfY) return {cx + x, cy + y, true};
    }
    // Only the direction across the screen matters now. Straight behind points down, as "turn round".
    f64 x = local.x, y = -local.y;
    if (std::abs(x) < 1e-9 && std::abs(y) < 1e-9) y = 1.0;
    const f64 reach = std::min(halfX / std::max(std::abs(x), 1e-12), halfY / std::max(std::abs(y), 1e-12));
    return {cx + x * reach, cy + y * reach, false};
}

} // namespace exo::game
