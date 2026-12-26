#pragma once
// A frozen moon with thin air: rolling snowfields, frozen seas broken by cracks and pressure ridges, and bare rock
// ranges standing out of the ice, with moraine at their feet. No open water, nothing alive.
#include "noise/fractal.h"
#include "world/planet.h"

#include <array>

namespace exo::planet {

// Indices stored in SurfaceSample::biomes; assets/terrain/ice.biomes and assets/scatter/ice.scatter use them.
inline constexpr std::array<const char*, 4> kIceBiomeNames = {"snowfield", "sea ice", "rock", "moraine"};

class IceSurface final : public PlanetSurface {
public:
    // `desc` gives the size, gravity, air and seed. Its elevation limits are kept to.
    explicit IceSurface(const PlanetDesc& desc);

    [[nodiscard]] const PlanetDesc& desc() const override { return m_desc; }
    [[nodiscard]] f64 elevation(const dvec3& direction, f64 minWavelength) const override;
    [[nodiscard]] SurfaceSample sample(const dvec3& direction, f64 minWavelength) const override;

private:
    struct Ground {
        noise::Jet height;
        f64 sea = 0.0, rock = 0.0, moraine = 0.0; // 0..1 each
    };
    [[nodiscard]] Ground evaluate(const dvec3& direction, f64 minWavelength) const;

    PlanetDesc m_desc;
    noise::Fractal m_highlands, m_rangeCountry, m_peaks, m_cracks, m_ridges, m_hills, m_drifts, m_bumps;
};

} // namespace exo::planet
