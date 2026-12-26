#pragma once
// An airless, cratered ball of rock: the moon.
//
// Craters come in sizes that halve, from cells half the radius across (craters under a quarter of it) down to a few
// metres. Each size has its own grid of cells in space, and each cell may hold one crater, so any point needs only its
// eight nearest cells per size.
#include "noise/fractal.h"
#include "world/planet.h"

#include <array>

namespace exo::planet {

// Indices stored in SurfaceSample::biomes; assets/terrain/moon.biomes has a section for each.
inline constexpr std::array<const char*, 2> kCraterBiomeNames = {"regolith", "ejecta"};

class CraterSurface final : public PlanetSurface {
public:
    // `desc` gives the size, gravity and seed. Its elevation limits are kept to.
    explicit CraterSurface(const PlanetDesc& desc);

    [[nodiscard]] const PlanetDesc& desc() const override { return m_desc; }
    [[nodiscard]] f64 elevation(const dvec3& direction, f64 minWavelength) const override;
    [[nodiscard]] SurfaceSample sample(const dvec3& direction, f64 minWavelength) const override;

private:
    struct Ground {
        f64 height = 0.0;
        dvec3 gradient{0.0};
        f64 ejecta = 0.0; // 0..1, how much freshly thrown rock lies here
    };
    static constexpr int kMaxSizes = 16;
    [[nodiscard]] Ground evaluate(const dvec3& direction, f64 minWavelength) const;

    PlanetDesc m_desc;
    noise::Fractal m_swell; // the broad rise and fall under the craters
    f64 m_swellHeight = 0.0;
    std::array<Seed, kMaxSizes> m_seeds{};
    std::array<f64, kMaxSizes> m_cells{}; // metres across
    int m_sizes = 0;
};

} // namespace exo::planet
