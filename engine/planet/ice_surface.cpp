#include "planet/ice_surface.h"

#include <algorithm>

namespace exo::planet {
namespace {

using noise::Jet;

// Real sizes in metres, as on the other worlds.
constexpr f64 kPeakHeight = 1100.0;
constexpr f64 kRidgeHeight = 14.0;
constexpr f64 kCrackDepth = 40.0;
constexpr f64 kCrackWidth = 90.0;
constexpr f64 kHillHeight = 70.0;
constexpr f64 kDriftHeight = 2.2;
constexpr f64 kBumpHeight = 0.3;

} // namespace

IceSurface::IceSurface(const PlanetDesc& desc) : m_desc(desc) {
    m_desc.hasOcean = false;
    m_desc.seaLevel = m_desc.minElevation;
    const Seed seed = desc.seed;
    const auto field = [&seed](const char* name, f64 wavelength, int octaves, f64 gain = 0.5) {
        return noise::Fractal({.wavelength = wavelength, .octaves = octaves, .gain = gain}, seed.child(name));
    };
    m_highlands = field("highlands", 1.1 * desc.radius, 10);
    m_rangeCountry = field("range country", 0.45 * desc.radius, 3);
    m_peaks = field("peaks", 9e3, 8, 0.5);
    m_cracks = field("cracks", 2.6e3, 4, 0.4);
    m_ridges = field("ridges", 700.0, 3, 0.45);
    m_hills = field("hills", 2.5e3, 5, 0.45);
    m_drifts = field("drifts", 55.0, 3, 0.4);
    m_bumps = field("bumps", 8.0, 3, 0.45);
}

IceSurface::Ground IceSurface::evaluate(const dvec3& direction, f64 minWavelength) const {
    const dvec3 p = direction * m_desc.radius;
    const Jet highlands = m_highlands.fbm(p, minWavelength);
    Ground g;

    // Low ground is frozen sea: level, at one height.
    const Jet sea = noise::smoothstep(-0.15, -0.55, highlands);
    const Jet land = Jet(1.0) - sea;
    g.sea = sea.value;
    g.height = highlands * land * (0.2 * m_desc.maxElevation) + sea * (-0.05 * m_desc.maxElevation);

    // Mountain ranges, where the country allows them.
    const Jet range = noise::smoothstep(0.1, 0.9, m_rangeCountry.fbm(p, minWavelength)) * land;
    Jet peaks;
    if (range.value > 0.0) {
        peaks = m_peaks.ridged(p, minWavelength) * range;
        g.height += peaks * kPeakHeight;
    }

    g.height += m_hills.fbm(p, minWavelength) * land * kHillHeight;

    // On the sea, cracks follow the zero line of a noise field, with ice heaved up beside them.
    const f64 seen = noise::detailWeight(2.0 * kCrackWidth, minWavelength);
    f64 crack = 0.0;
    if (sea.value > 0.0 && seen > 0.0) {
        const Jet line = noise::softAbs(m_cracks.fbm(p, minWavelength), 4e-4);
        const Jet cut = noise::smoothstep(0.05, 0.012, line) * sea * seen;
        const Jet heave = noise::smoothstep(0.2, 0.06, line) * sea * seen;
        crack = cut.value;
        g.height += cut * -kCrackDepth;
        g.height += m_ridges.ridged(p, minWavelength) * heave * kRidgeHeight;
    }

    // Wind piles the snow into drifts.
    g.height += m_drifts.ridged(p, minWavelength) * land * kDriftHeight;
    g.height += m_bumps.fbm(p, minWavelength) * kBumpHeight;

    // Peaks and the walls of cracks show their rock or old ice; broken stone lies round the peaks' feet.
    g.rock = std::max(noise::smoothstep(0.55, 0.85, peaks).value, crack);
    g.moraine = noise::smoothstep(0.25, 0.45, peaks).value;

    if (g.height.value < m_desc.minElevation || g.height.value > m_desc.maxElevation)
        g.height = Jet(std::clamp(g.height.value, m_desc.minElevation, m_desc.maxElevation));
    return g;
}

f64 IceSurface::elevation(const dvec3& direction, f64 minWavelength) const {
    return evaluate(direction, minWavelength).height.value;
}

SurfaceSample IceSurface::sample(const dvec3& direction, f64 minWavelength) const {
    const Ground g = evaluate(direction, minWavelength);
    SurfaceSample s;
    s.elevation = g.height.value;
    s.slope = g.height.gradient - direction * glm::dot(g.height.gradient, direction);
    s.temperature = 120.0f;

    // Rock shows through first, then moraine, then the sea's ice; what is left is snow.
    const f64 rock = std::clamp(g.rock, 0.0, 1.0), moraine = (1.0 - rock) * g.moraine,
              sea = (1.0 - rock - moraine) * g.sea;
    const f64 weights[4] = {std::max(1.0 - rock - moraine - sea, 0.0), sea, rock, moraine};
    std::array<u8, 4> order = {0, 1, 2, 3};
    std::stable_sort(order.begin(), order.end(), [&](u8 a, u8 b) { return weights[a] > weights[b]; });
    for (size_t i = 0; i < 4; ++i) {
        s.biomes[i] = order[i];
        s.weights[i] = static_cast<f32>(weights[order[i]]);
    }
    return s;
}

} // namespace exo::planet
