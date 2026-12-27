#pragma once
// A plain stand-in hull until a sourced model is chosen: flat-shaded triangles in the ship's body axes, matching
// the contact points the physics uses.
#include "core/types.h"

#include <vector>

namespace exo::flight {

struct ShapeVertex {
    vec3 position, normal;
};
struct Shape {
    std::vector<ShapeVertex> vertices;
    std::vector<u32> indices; // counter-clockwise from outside
};

[[nodiscard]] Shape makeShipShape(bool gearDown);

} // namespace exo::flight
