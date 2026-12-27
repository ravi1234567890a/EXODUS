#pragma once
// A dry, rust-coloured world with thin air: plains, dune fields, mesas, canyons and salt flats. No water, nothing alive.
#include "noise/fractal.h"
#include "world/planet.h"

#include <array>

namespace exo::planet {

// Indices stored in SurfaceSample::biomes; assets/terrain/desert.biomes and assets/scatter/desert.scatter use them.
inline constexpr std::array<const char*, 4> kDesertBiomeNames = {"dunes", "plain", "rock", "salt"};

class DesertSurface final : public PlanetSurface {
public:
    // `desc` gives the size, gravity, air and seed. Its elevation limits are kept to.
    explicit DesertSurface(const PlanetDesc& desc);

    [[nodiscard]] const PlanetDesc& desc() const override { return m_desc; }
    [[nodiscard]] f64 elevation(const dvec3& direction, f64 minWavelength) const override;
    [[nodiscard]] SurfaceSample sample(const dvec3& direction, f64 minWavelength) const override;

private:
    struct Ground {
        noise::Jet height;
        f64 dunes = 0.0, rock = 0.0, salt = 0.0; // 0..1 each
    };
    [[nodiscard]] Ground evaluate(const dvec3& direction, f64 minWavelength) const;

    PlanetDesc m_desc;
    noise::Fractal m_highlands, m_mesas, m_canyons, m_canyonCountry, m_duneCountry, m_dunes, m_hills, m_bumps;
};

} // namespace exo::planet
