#include "planet/desert_surface.h"

#include <algorithm>

namespace exo::planet {
namespace {

using noise::Jet;

// Real sizes in metres, as on the home planet: gravity and wind set them, not the size of the world.
constexpr f64 kMesaHeight = 320.0;
constexpr f64 kCanyonDepth = 900.0;
constexpr f64 kCanyonWidth = 3000.0;
constexpr f64 kDuneHeight = 28.0;
constexpr f64 kDuneSpacing = 420.0;
constexpr f64 kHillHeight = 90.0;
constexpr f64 kBumpHeight = 0.5;

} // namespace

DesertSurface::DesertSurface(const PlanetDesc& desc) : m_desc(desc) {
    m_desc.hasOcean = false;
    m_desc.seaLevel = m_desc.minElevation;
    const Seed seed = desc.seed;
    const auto field = [&seed](const char* name, f64 wavelength, int octaves, f64 gain = 0.5) {
        return noise::Fractal({.wavelength = wavelength, .octaves = octaves, .gain = gain}, seed.child(name));
    };
    m_highlands = field("highlands", 0.9 * desc.radius, 11);
    m_mesas = field("mesas", 26e3, 8, 0.45);
    m_canyons = field("canyons", 90e3, 9, 0.45);
    m_canyonCountry = field("canyon country", 0.5 * desc.radius, 3);
    m_duneCountry = field("dune country", 120e3, 4);
    m_dunes = field("dunes", kDuneSpacing, 2, 0.35);
    m_hills = field("hills", 4e3, 6);
    m_bumps = field("bumps", 60.0, 5, 0.45);
}

DesertSurface::Ground DesertSurface::evaluate(const dvec3& direction, f64 minWavelength) const {
    const dvec3 p = direction * m_desc.radius;
    const Jet highlands = m_highlands.fbm(p, minWavelength);
    Ground g;
    g.height = highlands * (0.22 * m_desc.maxElevation);

    // The lowest ground holds dried-out lake beds, which are flat.
    const Jet basin = noise::smoothstep(-0.7, -1.3, highlands);
    const Jet open = Jet(1.0) - basin;
    g.salt = basin.value;

    // Flat-topped mesas with cliffs round them, in two storeys.
    const Jet m = m_mesas.fbm(p, minWavelength);
    const Jet storeys = noise::smoothstep(0.55, 0.72, m) + noise::smoothstep(1.35, 1.5, m) * 0.7;
    g.height += storeys * open * kMesaHeight;

    // Canyons follow the zero line of a noise field, where the country allows them.
    const Jet country = noise::smoothstep(0.2, 0.9, m_canyonCountry.fbm(p, minWavelength));
    const f64 seen = noise::detailWeight(2.0 * kCanyonWidth, minWavelength);
    Jet canyon;
    if (country.value > 0.0 && seen > 0.0) {
        canyon = noise::smoothstep(0.16, 0.04, noise::softAbs(m_canyons.fbm(p, minWavelength), 4e-4)) * country * open;
        canyon = canyon * seen;
        g.height += canyon * -kCanyonDepth;
    }

    const Jet dunes = noise::smoothstep(0.1, 0.8, m_duneCountry.fbm(p, minWavelength)) * open;
    g.dunes = dunes.value;
    // ridged() keeps its mean where detail is left out, so coarse patches stand at the same height.
    if (dunes.value > 0.0) g.height += m_dunes.ridged(p, minWavelength) * dunes * kDuneHeight;

    g.height += m_hills.fbm(p, minWavelength) * (open - dunes * 0.7) * kHillHeight;
    g.height += m_bumps.fbm(p, minWavelength) * open * kBumpHeight;

    // Bare rock on the cliffs and in the canyons.
    const f64 cliff = noise::smoothstep(0.4, 0.6, m).value - noise::smoothstep(0.75, 0.95, m).value;
    g.rock = std::clamp(std::max(cliff, canyon.value), 0.0, 1.0);

    if (g.height.value < m_desc.minElevation || g.height.value > m_desc.maxElevation)
        g.height = Jet(std::clamp(g.height.value, m_desc.minElevation, m_desc.maxElevation));
    return g;
}

f64 DesertSurface::elevation(const dvec3& direction, f64 minWavelength) const {
    return evaluate(direction, minWavelength).height.value;
}

SurfaceSample DesertSurface::sample(const dvec3& direction, f64 minWavelength) const {
    const Ground g = evaluate(direction, minWavelength);
    SurfaceSample s;
    s.elevation = g.height.value;
    s.slope = g.height.gradient - direction * glm::dot(g.height.gradient, direction);
    s.temperature = 245.0f;

    // Rock shows through first, then salt, then sand; what is left is stony plain.
    const f64 rock = g.rock, salt = (1.0 - rock) * g.salt, dunes = (1.0 - rock - salt) * g.dunes;
    const f64 weights[4] = {dunes, std::max(1.0 - rock - salt - dunes, 0.0), rock, salt};
    std::array<u8, 4> order = {0, 1, 2, 3};
    std::stable_sort(order.begin(), order.end(), [&](u8 a, u8 b) { return weights[a] > weights[b]; });
    for (size_t i = 0; i < 4; ++i) {
        s.biomes[i] = order[i];
        s.weights[i] = static_cast<f32>(weights[order[i]]);
    }
    return s;
}

} // namespace exo::planet
