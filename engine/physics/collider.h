#pragma once
// Solid shapes of a model, for walking into wrecks and flying into rocks: a list of oriented boxes per variant.
// tools/assets/collision.py writes them to assets/collision/<model>.ini.
//
// Everything is in model space (the space of the variant's mesh), in metres. The caller transforms.
#include "core/result.h"
#include "core/types.h"

#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace exo::physics {

struct Box {
    dvec3 centre{0.0};
    dvec3 half{0.0};              // half extents along the box's own axes
    dquat rotation{1, 0, 0, 0};   // box axes to model space
};

struct Collider {
    std::vector<Box> boxes;
    dvec3 boundsMin{0.0}, boundsMax{0.0}; // around all boxes

    static Collider fromBoxes(std::vector<Box> boxes);
};

// By variant name, as in the model file. A variant that is not listed cannot be touched.
using ColliderSet = std::map<std::string, Collider>;

Result<ColliderSet> parseColliders(std::string_view text);
Result<ColliderSet> loadColliders(const std::string& path);

struct Push {
    dvec3 normal{0, 1, 0}; // unit, out of the solid
    f64 depth = 0;         // move the sphere this far along normal to free it
};

// The deepest overlap of a sphere with the collider, if any. A radius of 0 tests a point.
[[nodiscard]] std::optional<Push> pushSphere(const Collider& collider, const dvec3& centre, f64 radius);

struct RayHit {
    f64 distance = 0; // along the ray, in metres
    dvec3 normal{0, 1, 0};
};

// The first surface a ray meets within maxDistance. `direction` must be of unit length. A ray that starts inside
// a box does not hit that box.
[[nodiscard]] std::optional<RayHit> raycast(const Collider& collider, const dvec3& origin, const dvec3& direction,
                                            f64 maxDistance);

} // namespace exo::physics
