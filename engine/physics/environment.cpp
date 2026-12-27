#include "physics/environment.h"

#include <algorithm>
#include <cmath>

namespace exo::physics {

dvec3 gravity(const PlanetDesc& planet, const dvec3& position) {
    const f64 r2 = glm::dot(position, position);
    if (r2 < 1.0) return dvec3(0.0);
    const f64 r = std::sqrt(r2);
    // Below the surface (inside a crater) the inverse square is still close enough.
    return position * (-planet.surfaceGravity * planet.radius * planet.radius / (r2 * r));
}

f64 airDensity(const PlanetDesc& planet, f64 altitude) {
    const f64 top = planet.atmosphereHeight;
    if (top <= 0.0 || altitude >= top) return 0.0;
    constexpr f64 kSeaLevelDensity = 1.225;
    const f64 scaleHeight = top / 8.0;
    // The last fifth fades to nothing, so that crossing the top causes no jolt.
    const f64 fade = std::clamp((top - altitude) / (0.2 * top), 0.0, 1.0);
    return kSeaLevelDensity * std::exp(-std::max(altitude, -2000.0) / scaleHeight) * fade;
}

f64 heatingTemperature(f64 density, f64 speed, f64 noseRadius, f64 ambient) {
    constexpr f64 kSuttonGraves = 1.74e-4, kEmissivity = 0.8, kStefanBoltzmann = 5.67e-8;
    const f64 flux = kSuttonGraves * std::sqrt(density / noseRadius) * speed * speed * speed;
    const f64 a2 = ambient * ambient;
    return std::sqrt(std::sqrt(flux / (kEmissivity * kStefanBoltzmann) + a2 * a2));
}

} // namespace exo::physics
