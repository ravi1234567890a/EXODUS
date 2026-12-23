// Only + - * / and sqrt on doubles here, like all generation code.
#include "planet/sites.h"

#include "core/assert.h"
#include "noise/fractal.h"

#include <algorithm>
#include <cmath>

namespace exo::planet {
namespace {

constexpr int kLandingAreas = 40;    // tried before giving up
constexpr int kTries = 4000;         // places tried for each site
constexpr f64 kTurn = 6.283185307179586;

dvec3 unit(const dvec3& v) { return v / std::sqrt(glm::dot(v, v)); }

// A uniform point of the unit ball.
dvec3 inUnitBall(Random& random) {
    for (;;) {
        dvec3 d{0.0};
        d.x = random.range(-1, 1);
        d.y = random.range(-1, 1);
        d.z = random.range(-1, 1);
        const f64 squared = glm::dot(d, d);
        if (squared <= 1.0 && squared > 0.01) return d;
    }
}

f64 distance(const dvec3& a, const dvec3& b, f64 radius) {
    const dvec3 d = a - b;
    return radius * std::sqrt(glm::dot(d, d)); // the chord, which for sites kilometres apart is the arc
}

// Whether a pad can be built at `direction`: the right kind of ground, gentle enough and dry, out to where the
// blend ends.
bool suits(const PlanetSurface& surface, const SiteRequest& want, const dvec3& direction, f64& elevation) {
    const SurfaceSample centre = surface.sample(direction, 0.0);
    if (centre.elevation < want.minElevation || centre.elevation > want.maxElevation) return false;
    if (!want.biomes.empty() && std::find(want.biomes.begin(), want.biomes.end(), centre.biomes[0]) == want.biomes.end())
        return false;
    const f64 steepness = std::sqrt(glm::dot(centre.slope, centre.slope));
    if (steepness < want.minSlope || steepness > want.maxSlope) return false;
    if (centre.waterElevation >= centre.elevation) return false;

    const TangentFrame f = tangentFrame(direction);
    constexpr f64 kDiagonal = 0.7071067811865476;
    constexpr f64 ring[8][2] = {{1, 0},  {kDiagonal, kDiagonal},   {0, 1},  {-kDiagonal, kDiagonal},
                                {-1, 0}, {-kDiagonal, -kDiagonal}, {0, -1}, {kDiagonal, -kDiagonal}};
    for (const f64 reach : {1.0, 2.0}) {
        const f64 step = reach * want.padRadius / surface.desc().radius;
        for (const auto& r : ring) {
            const SurfaceSample s = surface.sample(unit(direction + f.east * (r[0] * step) + f.north * (r[1] * step)), 0);
            if (s.waterElevation >= s.elevation || s.elevation <= surface.desc().seaLevel) return false;
            if (reach == 1.0 && std::sqrt(glm::dot(s.slope, s.slope)) > want.maxSlope) return false;
        }
    }
    elevation = centre.elevation;
    return true;
}

} // namespace

Result<std::vector<PlacedSite>> placeSites(const PlanetSurface& surface, std::span<const SiteRequest> requests) {
    if (requests.empty()) return std::vector<PlacedSite>{};
    const f64 radius = surface.desc().radius;
    const Seed seed = surface.desc().seed.child("site");
    std::string missing = requests[0].id;

    for (int area = 0; area < kLandingAreas; ++area) {
        std::vector<PlacedSite> placed;
        for (const SiteRequest& want : requests) {
            EXO_ASSERT(want.padRadius > 0.0);
            Random random(seed.child(want.id.c_str(), static_cast<u64>(area)));
            bool found = false;
            for (int i = 0; i < kTries && !found; ++i) {
                dvec3 direction{0.0};
                if (placed.empty()) {
                    direction = unit(inUnitBall(random));
                    if (std::fabs(direction.y) > 0.75) continue; // not on the ice caps
                } else {
                    // Uniform over the ring of allowed distances around the landing area.
                    const dvec3 home = placed[0].direction;
                    const TangentFrame f = tangentFrame(home);
                    const dvec3 v = inUnitBall(random);
                    const f64 length = std::sqrt(v.x * v.x + v.y * v.y);
                    if (length < 0.05) continue;
                    const f64 inner = want.minDistance * want.minDistance, outer = want.maxDistance * want.maxDistance;
                    const f64 away = std::sqrt(random.range(inner, outer)) / radius;
                    direction = unit(home + (f.east * (v.x / length) + f.north * (v.y / length)) * away);
                    const f64 d = distance(direction, home, radius);
                    if (d < want.minDistance || d > want.maxDistance) continue;
                }
                const bool crowded = std::any_of(placed.begin(), placed.end(), [&](const PlacedSite& other) {
                    return distance(direction, other.direction, radius) <
                           std::max(want.minSpacing, 2.0 * (want.padRadius + other.padRadius));
                });
                f64 elevation = 0.0;
                if (crowded || !suits(surface, want, direction, elevation)) continue;
                placed.push_back({want.id, direction, elevation, random.range(0.0, kTurn), want.padRadius});
                found = true;
            }
            if (!found) {
                missing = want.id;
                break;
            }
        }
        if (placed.size() == requests.size()) return placed;
    }
    return Error{"no place on this planet for site '" + missing + "'"};
}

SiteSurface::SiteSurface(std::shared_ptr<const PlanetSurface> base, std::vector<PlacedSite> sites)
    : m_base(std::move(base)), m_sites(std::move(sites)) {
    EXO_ASSERT(m_base);
}

void SiteSurface::level(const dvec3& direction, f64 minWavelength, f64& ground, dvec3* slope, f64* water) const {
    const f64 radius = m_base->desc().radius;
    for (const PlacedSite& site : m_sites) {
        const dvec3 offset = (direction - site.direction) * radius;
        const f64 squared = glm::dot(offset, offset);
        if (squared >= 4.0 * site.padRadius * site.padRadius) continue;
        // Coarse levels cannot show a pad, so it fades out with the other detail of its size.
        const f64 shown = noise::detailWeight(4.0 * site.padRadius, minWavelength);
        const f64 away = std::sqrt(squared);
        const f64 t = std::clamp(2.0 - away / site.padRadius, 0.0, 1.0);
        const f64 weight = t * t * (3.0 - 2.0 * t) * shown;
        const f64 change = (site.elevation - ground) * weight;
        if (slope) {
            *slope = *slope * (1.0 - weight);
            if (t > 0.0 && t < 1.0) {
                const f64 rate = -6.0 * t * (1.0 - t) / site.padRadius * shown; // of the weight, per metre away
                const dvec3 outward = offset - direction * glm::dot(offset, direction);
                *slope += outward * ((site.elevation - ground) * rate / away);
            }
        }
        ground += change;
        if (water && change < 0.0) *water = std::max(m_base->desc().seaLevel, *water + change);
        return; // pads never overlap
    }
}

f64 SiteSurface::elevation(const dvec3& direction, f64 minWavelength) const {
    f64 ground = m_base->elevation(direction, minWavelength);
    level(direction, minWavelength, ground, nullptr, nullptr);
    return ground;
}

SurfaceSample SiteSurface::sample(const dvec3& direction, f64 minWavelength) const {
    SurfaceSample s = m_base->sample(direction, minWavelength);
    level(direction, minWavelength, s.elevation, &s.slope, &s.waterElevation);
    return s;
}

void SiteSurface::elevations(std::span<const dvec3> directions, f64 minWavelength, std::span<f64> out) const {
    m_base->elevations(directions, minWavelength, out);
    for (size_t i = 0; i < directions.size(); ++i) level(directions[i], minWavelength, out[i], nullptr, nullptr);
}

void SiteSurface::sampleBatch(std::span<const dvec3> directions, f64 minWavelength,
                              std::span<SurfaceSample> out) const {
    m_base->sampleBatch(directions, minWavelength, out);
    for (size_t i = 0; i < directions.size(); ++i)
        level(directions[i], minWavelength, out[i].elevation, &out[i].slope, &out[i].waterElevation);
}

void SiteSurface::elevationsAndWater(std::span<const dvec3> directions, f64 minWavelength, std::span<f64> ground,
                                     std::span<f64> water) const {
    m_base->elevationsAndWater(directions, minWavelength, ground, water);
    for (size_t i = 0; i < directions.size(); ++i)
        level(directions[i], minWavelength, ground[i], nullptr, &water[i]);
}

} // namespace exo::planet
