#include "world/planet.h"

namespace exo {

dvec3 surfaceNormal(const PlanetDesc& planet, const dvec3& direction, const SurfaceSample& s) {
    // Walking one metre on the reference sphere covers (radius + elevation) / radius metres at the surface.
    return glm::normalize(direction - s.slope * (planet.radius / (planet.radius + s.elevation)));
}

TangentFrame tangentFrame(const dvec3& direction) {
    const dvec3 up = glm::normalize(direction);
    dvec3 east = glm::cross(dvec3(0, 1, 0), up);
    const f64 length = glm::length(east);
    // At a pole every direction is south; pick a fixed one.
    east = length > 1e-9 ? east / length : dvec3(1, 0, 0);
    return {east, up, glm::cross(up, east)};
}

} // namespace exo
