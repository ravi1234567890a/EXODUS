#pragma once
// A smooth analytic planet for terrain tests: plane waves through the sphere, one per octave, with an exact gradient.
#include "world/planet.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace exo::test {

class WavePlanet final : public PlanetSurface {
public:
    explicit WavePlanet(f64 radius = 1.5e6, f64 longest = 1.0e6, f64 shortest = 2.0, f64 steepness = 0.01) {
        m_desc.radius = radius;
        Random random(Seed{11}.child("wave planet"));
        for (f64 wavelength = longest; wavelength >= shortest; wavelength *= 0.5) {
            const dvec3 axis(random.range(-1, 1), random.range(-1, 1), random.range(-1, 1));
            const f64 amplitude = std::min(steepness * wavelength, 3000.0);
            m_waves.push_back(
                {glm::normalize(axis) * (6.283185307179586 * radius / wavelength), amplitude, wavelength});
            m_desc.maxElevation += amplitude;
        }
        m_desc.minElevation = -m_desc.maxElevation;
    }

    const PlanetDesc& desc() const override { return m_desc; }
    f64 elevation(const dvec3& direction, f64 minWavelength) const override {
        return sample(direction, minWavelength).elevation;
    }
    SurfaceSample sample(const dvec3& direction, f64 minWavelength) const override {
        SurfaceSample s;
        dvec3 gradient(0.0);
        for (const Wave& w : m_waves) {
            const f64 keep = std::clamp(w.length / std::max(minWavelength, 1e-9) - 1.0, 0.0, 1.0);
            if (keep == 0.0) break;
            const f64 phase = glm::dot(w.k, direction);
            s.elevation += keep * w.amplitude * std::sin(phase);
            gradient += w.k * (keep * w.amplitude * std::cos(phase));
        }
        s.slope = (gradient - direction * glm::dot(gradient, direction)) / m_desc.radius;
        return s;
    }

private:
    struct Wave {
        dvec3 k;
        f64 amplitude, length;
    };
    PlanetDesc m_desc;
    std::vector<Wave> m_waves;
};

} // namespace exo::test
