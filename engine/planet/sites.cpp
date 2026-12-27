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

// ------------------------------------------------------------------ views

// Whether the straight way from `home` to `there` is dry but for the odd stream.
bool dryWalk(const PlanetSurface& surface, const dvec3& home, const dvec3& there) {
    constexpr int kSteps = 64;
    dvec3 points[kSteps];
    for (int i = 0; i < kSteps; ++i) points[i] = unit(home + (there - home) * ((i + 0.5) / kSteps));
    f64 ground[kSteps], water[kSteps];
    surface.elevationsAndWater(points, 20.0, ground, water);
    int wet = 0;
    for (int i = 0; i < kSteps; ++i)
        if (water[i] > ground[i]) ++wet;
    return wet <= kSteps / 20;
}

constexpr int kViewCandidates = 30000;// places looked at briefly
constexpr int kViewKept = 48;         // of those, looked at closely

// A point `metres` from `home` along a compass direction given as (east, north), a unit vector.
dvec3 away(const dvec3& home, const TangentFrame& f, f64 east, f64 north, f64 metres, f64 radius) {
    return unit(home + (f.east * east + f.north * north) * (metres / radius));
}

// How far ground `height` above the eye at `metres` rises above the level, as rise over run; the planet curves away.
f64 rise(f64 height, f64 metres, f64 radius) { return height / metres - metres / (2.0 * radius); }

// A rough look: enough to drop the plains. Negative means no good.
f64 glance(const PlanetSurface& surface, const SiteRequest& want, const dvec3& home) {
    const f64 radius = surface.desc().radius;
    const TangentFrame f = tangentFrame(home);
    constexpr f64 kHalf = 0.5, kRoot3 = 0.8660254037844386;
    constexpr f64 ahead[3][2] = {{0, 1}, {kHalf, kRoot3}, {-kHalf, kRoot3}};
    constexpr f64 around[4][2] = {{1, 0}, {0, -1}, {-1, 0}, {0, 1}};
    dvec3 points[14];
    f64 metres[14] = {};
    int n = 0;
    points[n++] = home;
    for (const auto& a : around) points[n++] = away(home, f, a[0], a[1], want.padRadius, radius);
    for (const auto& a : ahead)
        for (const f64 d : {800.0, 1800.0, 3500.0}) {
            metres[n] = d;
            points[n++] = away(home, f, a[0], a[1], d, radius);
        }
    f64 height[14];
    surface.elevations(std::span(points, 14), 60.0, height);
    const f64 here = height[0];
    if (here < want.minElevation || here > want.maxElevation) return -1.0;
    for (int i = 1; i < 5; ++i)
        if (std::fabs(height[i] - here) > want.maxSlope * want.padRadius) return -1.0;
    f64 highest = 0.0;
    for (int i = 5; i < 14; ++i) highest = std::max(highest, rise(height[i] - here - 8.0, metres[i], radius));
    return std::min(highest, 0.25);
}

// The whole horizon, seen from the height of the camera behind a landed ship.
f64 viewScore(const PlanetSurface& surface, const dvec3& home, f64 elevation) {
    constexpr int kBearings = 24; // every 15 degrees, from north
    constexpr f64 kCos = 0.9659258262890683, kSin = 0.25881904510252074;
    constexpr f64 kDistances[] = {150, 260, 420, 650, 950, 1350, 1900, 2700, 3800, 5300, 7500};
    constexpr int kCount = static_cast<int>(std::size(kDistances));
    const f64 radius = surface.desc().radius;
    const TangentFrame f = tangentFrame(home);
    std::vector<dvec3> points;
    points.reserve(size_t{kBearings} * kCount);
    f64 east = 0.0, north = 1.0;
    for (int b = 0; b < kBearings; ++b) {
        for (const f64 d : kDistances) points.push_back(away(home, f, east, north, d, radius));
        const f64 turned = east * kCos + north * kSin;
        north = north * kCos - east * kSin;
        east = turned;
    }
    std::vector<f64> ground(points.size()), water(points.size());
    surface.elevationsAndWater(points, 30.0, ground, water);

    f64 skyline[kBearings];
    f64 shore = 0.0, height = 0.0; // of the highest ground in front, above the pad
    for (int b = 0; b < kBearings; ++b) {
        skyline[b] = -1.0;
        const bool infront = b <= 3 || b >= kBearings - 3; // within 45 degrees of north
        for (int k = 0; k < kCount; ++k) {
            const size_t at = static_cast<size_t>(b * kCount + k);
            const f64 seen = std::max(ground[at], water[at]);
            skyline[b] = std::max(skyline[b], rise(seen - elevation - 8.0, kDistances[k], radius));
            if (infront && water[at] > ground[at]) shore = 0.03;
            if (infront) height = std::max(height, ground[at] - elevation);
        }
    }
    f64 landmark = -1.0, sides = 0.0;
    for (const int b : {0, 1, 2, kBearings - 2, kBearings - 1}) landmark = std::max(landmark, skyline[b]);
    f64 sorted[kBearings];
    std::copy(skyline, skyline + kBearings, sorted);
    std::sort(sorted, sorted + kBearings);
    const f64 usual = sorted[kBearings / 2];
    for (int b = 0; b < kBearings; ++b) sides += std::clamp(skyline[b], 0.0, 0.1) / kBearings;
    // Best is something that stands clearly above the rest of the horizon, between 7 and 14 degrees up, with hills
    // elsewhere. Higher than that fills the screen, and a ring of walls hides everything behind it.
    f64 score = std::clamp(landmark, 0.0, 0.24) - std::max(0.0, landmark - 0.24);
    score += 0.8 * std::clamp(landmark - usual, 0.0, 0.18) + sides + shore;
    score -= std::max(0.0, sorted[kBearings / 4] - 0.12);
    // A real mountain, with its crags and gullies, is worth more than a mound close by that looks as high.
    score += std::min(height, 1500.0) / 10000.0;
    return score;
}

struct Spot {
    f64 score = 0.0;
    dvec3 direction{0.0};
    f64 elevation = 0.0;
};

// Suitable places for the first site, the best view first.
std::vector<Spot> viewSpots(const PlanetSurface& surface, const SiteRequest& want) {
    Random random(surface.desc().seed.child("view", 0));
    std::vector<Spot> seen;
    for (int i = 0; i < kViewCandidates; ++i) {
        const dvec3 direction = unit(inUnitBall(random));
        if (std::fabs(direction.y) > 0.75) continue;
        const f64 score = glance(surface, want, direction);
        if (score > 0.04) seen.push_back({score, direction, 0.0});
    }
    const auto better = [](const Spot& a, const Spot& b) { return a.score > b.score; };
    std::stable_sort(seen.begin(), seen.end(), better);
    std::vector<Spot> kept;
    for (const Spot& spot : seen) {
        if (kept.size() == kViewKept) break;
        f64 elevation = 0.0;
        if (!suits(surface, want, spot.direction, elevation)) continue;
        kept.push_back({viewScore(surface, spot.direction, elevation), spot.direction, elevation});
    }
    std::stable_sort(kept.begin(), kept.end(), better);
    return kept;
}

} // namespace

Result<std::vector<PlacedSite>> placeSites(const PlanetSurface& surface, std::span<const SiteRequest> requests) {
    if (requests.empty()) return std::vector<PlacedSite>{};
    const f64 radius = surface.desc().radius;
    const Seed seed = surface.desc().seed.child("site");
    std::string missing = requests[0].id;

    const std::vector<Spot> views = requests[0].view ? viewSpots(surface, requests[0]) : std::vector<Spot>{};
    const int viewAreas = static_cast<int>(views.size());

    // Landing areas with a view first, then any suitable one.
    for (int attempt = 0; attempt < viewAreas + kLandingAreas; ++attempt) {
        std::vector<PlacedSite> placed;
        const int area = attempt - (attempt < viewAreas ? 0 : viewAreas);
        if (attempt < viewAreas) {
            const Spot& spot = views[static_cast<size_t>(attempt)];
            placed.push_back({requests[0].id, spot.direction, spot.elevation, 0.0, requests[0].padRadius});
        }
        for (const SiteRequest& want : requests.subspan(placed.size())) {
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
                // Water around the landing area is part of the view, but the player has to get to the story on foot.
                if (requests[0].view && !placed.empty() && !dryWalk(surface, placed[0].direction, direction)) continue;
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
