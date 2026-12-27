#include "planet/crater_surface.h"

#include <algorithm>
#include <cmath>

namespace exo::planet {
namespace {

constexpr f64 kSmallestCell = 12.0; // metres
constexpr f64 kRimEnd = 1.45;       // radii from the middle where a crater's rim has died away
constexpr f64 kShare = 0.45;        // of the cells hold a crater

} // namespace

CraterSurface::CraterSurface(const PlanetDesc& desc) : m_desc(desc) {
    m_desc.hasOcean = false;
    m_desc.atmosphereHeight = 0.0;
    m_desc.seaLevel = m_desc.minElevation;
    m_swell = noise::Fractal({.wavelength = 1.2 * desc.radius, .octaves = 10}, desc.seed.child("swell"));
    m_swellHeight = 0.12 * desc.maxElevation;
    for (f64 cell = 0.5 * desc.radius; cell >= kSmallestCell && m_sizes < kMaxSizes; cell *= 0.5, ++m_sizes) {
        m_cells[static_cast<size_t>(m_sizes)] = cell;
        m_seeds[static_cast<size_t>(m_sizes)] = desc.seed.child("craters", static_cast<u64>(m_sizes));
    }
}

CraterSurface::Ground CraterSurface::evaluate(const dvec3& direction, f64 minWavelength) const {
    const dvec3 p = direction * m_desc.radius;
    Ground g;
    const noise::Jet swell = m_swell.fbm(p, minWavelength);
    g.height = swell.value * m_swellHeight;
    g.gradient = swell.gradient * m_swellHeight;

    for (int size = 0; size < m_sizes; ++size) {
        const f64 cell = m_cells[static_cast<size_t>(size)];
        // The biggest crater of this size reaches half a cell, rim and all.
        const f64 biggest = 0.5 * cell / kRimEnd;
        if (noise::detailWeight(2.0 * biggest, minWavelength) <= 0.0) break; // the rest are smaller still
        const Seed seed = m_seeds[static_cast<size_t>(size)];
        const dvec3 at = p / cell;
        const i64 x = static_cast<i64>(std::floor(at.x - 0.5)), y = static_cast<i64>(std::floor(at.y - 0.5)),
                  z = static_cast<i64>(std::floor(at.z - 0.5));
        for (i64 corner = 0; corner < 8; ++corner) {
            const i64 cx = x + (corner & 1), cy = y + ((corner >> 1) & 1), cz = z + (corner >> 2);
            Random r(Seed{hashLattice(seed, cx, cy, cz)});
            if (r.next01() >= kShare) continue;
            dvec3 middle(static_cast<f64>(cx), static_cast<f64>(cy), static_cast<f64>(cz));
            middle.x += r.next01();
            middle.y += r.next01();
            middle.z += r.next01();
            const f64 radius = biggest * r.range(0.45, 1.0);
            const dvec3 from = p - middle * cell;
            const f64 distance = glm::length(from);
            const f64 t = distance / radius;
            if (t >= kRimEnd) continue;
            const f64 weight = noise::detailWeight(2.0 * radius, minWavelength);
            if (weight <= 0.0) continue;

            // Small craters are a fifth as deep as their radius; big ones slump and flatten.
            const f64 depth = 0.2 * radius / (1.0 + radius / 6000.0) * weight;
            f64 height = 0.0, slope = 0.0; // slope is the change of height per radius
            if (t < 1.0) {
                height = depth * (t * t - 1.0);
                slope = depth * 2.0 * t;
            }
            const f64 u = (t - 1.0) / (kRimEnd - 1.0), bump = std::max(0.0, 1.0 - u * u);
            const f64 rim = 0.25 * depth;
            height += rim * bump * bump;
            slope += rim * 2.0 * bump * (-2.0 * u) / (kRimEnd - 1.0);
            g.height += height;
            if (distance > 0.0) g.gradient += from * (slope / (radius * distance));
            // Only larger craters throw out enough to colour the ground.
            if (radius > 100.0) g.ejecta = std::max(g.ejecta, bump * bump * weight);
        }
    }
    if (g.height < m_desc.minElevation || g.height > m_desc.maxElevation) {
        g.height = std::clamp(g.height, m_desc.minElevation, m_desc.maxElevation);
        g.gradient = dvec3(0.0);
    }
    return g;
}

f64 CraterSurface::elevation(const dvec3& direction, f64 minWavelength) const {
    return evaluate(direction, minWavelength).height;
}

SurfaceSample CraterSurface::sample(const dvec3& direction, f64 minWavelength) const {
    const Ground g = evaluate(direction, minWavelength);
    SurfaceSample s;
    s.elevation = g.height;
    s.slope = g.gradient - direction * glm::dot(g.gradient, direction);
    s.temperature = 220.0f;
    const auto ejecta = static_cast<f32>(g.ejecta);
    const bool mostly = ejecta > 0.5f;
    s.biomes[0] = mostly ? 1 : 0;
    s.biomes[1] = mostly ? 0 : 1;
    s.weights[0] = mostly ? ejecta : 1.0f - ejecta;
    s.weights[1] = 1.0f - s.weights[0];
    return s;
}

} // namespace exo::planet
