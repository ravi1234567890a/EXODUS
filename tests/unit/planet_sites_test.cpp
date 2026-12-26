// Story sites: found where the requests say, dry, and level once wrapped around the planet.
#include "planet/earthlike.h"
#include "planet/sites.h"

#include <doctest.h>

#include <algorithm>
#include <bit>
#include <cmath>
#include <memory>
#include <vector>

using namespace exo;
using namespace exo::planet;

namespace {

dvec3 unit(const dvec3& v) { return v / std::sqrt(glm::dot(v, v)); }

// Much what the first mission needs: somewhere gentle to land, plains, mountains and a third place.
std::vector<SiteRequest> mission() {
    const auto biome = [](Biome b) { return static_cast<u8>(b); };
    return {
        {.id = "landing",
         .biomes = {biome(Biome::Grassland), biome(Biome::TemperateForest), biome(Biome::Desert)},
         .maxElevation = 900,
         .maxSlope = 0.08,
         .padRadius = 40},
        {.id = "bow",
         .biomes = {biome(Biome::Grassland), biome(Biome::Desert)},
         .maxSlope = 0.15,
         .minDistance = 2000,
         .maxDistance = 6000,
         .minSpacing = 1500,
         .padRadius = 60},
        {.id = "habitat",
         .minElevation = 400,
         .maxSlope = 0.5,
         .minDistance = 2000,
         .maxDistance = 60000,
         .minSpacing = 1500},
        {.id = "core", .maxSlope = 0.3, .minDistance = 2000, .maxDistance = 8000, .minSpacing = 1500},
    };
}

f64 metres(const PlanetSurface& s, const dvec3& a, const dvec3& b) {
    return s.desc().radius * std::sqrt(glm::dot(a - b, a - b));
}

} // namespace

TEST_CASE("sites: the first mission fits on the game's planet, the same way every time") {
    // Seed 7 is the game's default; 42 the one the other planet tests use.
    for (const u64 seed : {u64{7}, u64{42}}) {
        CAPTURE(seed);
        const auto base = std::make_shared<EarthlikeSurface>(EarthlikeRecipe{.seed = Seed{seed}});
        const auto wanted = mission();
        auto result = placeSites(*base, wanted);
        REQUIRE_MESSAGE(result.ok(), (result.ok() ? "" : result.error()));
        const std::vector<PlacedSite> sites = *result;
        REQUIRE(sites.size() == wanted.size());
        for (size_t i = 0; i < sites.size(); ++i) {
            CHECK(sites[i].id == wanted[i].id);
            const SurfaceSample s = base->sample(sites[i].direction, 0);
            CHECK(s.elevation >= wanted[i].minElevation);
            CHECK(s.elevation <= wanted[i].maxElevation);
            CHECK(s.waterElevation < s.elevation);
            CHECK(glm::length(s.slope) <= wanted[i].maxSlope);
            if (i > 0) {
                const f64 away = metres(*base, sites[i].direction, sites[0].direction);
                CHECK(away >= wanted[i].minDistance);
                CHECK(away <= wanted[i].maxDistance);
            }
            for (size_t k = 0; k < i; ++k)
                CHECK(metres(*base, sites[i].direction, sites[k].direction) >= wanted[i].minSpacing);
        }
        const std::vector<PlacedSite> again = *placeSites(*base, wanted);
        for (size_t i = 0; i < sites.size(); ++i) {
            CHECK(again[i].direction == sites[i].direction);
            CHECK(again[i].heading == sites[i].heading);
        }
        // Adding a site later leaves the earlier ones where they were.
        auto more = wanted;
        more.push_back({.id = "vault", .maxSlope = 0.3, .minDistance = 1000, .maxDistance = 9000});
        const std::vector<PlacedSite> extended = *placeSites(*base, more);
        for (size_t i = 0; i < sites.size(); ++i) CHECK(extended[i].direction == sites[i].direction);
    }
}

TEST_CASE("sites: pads are level, with a true slope, and change nothing beyond them") {
    const auto base = std::make_shared<EarthlikeSurface>(EarthlikeRecipe{.seed = Seed{7}});
    const std::vector<PlacedSite> sites = *placeSites(*base, mission());
    const SiteSurface surface(base, sites);
    Random random(Seed{31});
    for (const PlacedSite& site : sites) {
        const TangentFrame f = tangentFrame(site.direction);
        std::vector<dvec3> points;
        for (int i = 0; i < 400; ++i) {
            const f64 spread = 3.0 * site.padRadius / surface.desc().radius;
            const f64 east = random.range(-spread, spread);
            const f64 north = random.range(-spread, spread);
            points.push_back(unit(site.direction + f.east * east + f.north * north));
        }
        std::vector<SurfaceSample> batch(points.size());
        std::vector<f64> heights(points.size()), ground(points.size()), water(points.size());
        surface.sampleBatch(points, 0, batch);
        surface.elevations(points, 0, heights);
        surface.elevationsAndWater(points, 0, ground, water);
        f64 worst = 0;
        for (size_t i = 0; i < points.size(); ++i) {
            const dvec3 d = points[i];
            const SurfaceSample s = surface.sample(d, 0);
            CHECK(s.elevation == batch[i].elevation);
            CHECK(s.elevation == heights[i]);
            CHECK(s.elevation == ground[i]);
            CHECK(s.waterElevation == water[i]);
            CHECK(s.waterElevation < s.elevation);
            const f64 away = metres(surface, d, site.direction);
            if (away < site.padRadius) {
                CHECK(std::fabs(s.elevation - site.elevation) < 1e-6);
                CHECK(glm::length(s.slope) < 1e-9);
            } else if (away >= 2.0 * site.padRadius) {
                CHECK(s.elevation == base->elevation(d, 0));
            }
            const TangentFrame here = tangentFrame(d);
            const f64 h = 0.01, step = h / surface.desc().radius;
            for (const dvec3& t : {here.east, here.north}) {
                const f64 numeric =
                    (surface.elevation(unit(d + t * step), 0) - surface.elevation(unit(d - t * step), 0)) / (2 * h);
                worst = std::max(worst, std::fabs(numeric - glm::dot(s.slope, t)) / (1.0 + std::fabs(numeric)));
            }
        }
        CHECK(worst < 2e-3);
    }
}

TEST_CASE("sites: an impossible request says which site it was") {
    const auto base = std::make_shared<EarthlikeSurface>(EarthlikeRecipe{.seed = Seed{7}});
    const std::vector<SiteRequest> wanted = {{.id = "nowhere", .minElevation = 2e4}};
    const auto result = placeSites(*base, wanted);
    REQUIRE_FALSE(result.ok());
    CHECK(result.error().find("nowhere") != std::string::npos);
}

TEST_CASE("sites: the same places everywhere") {
    // CI runs this with GCC and Visual Studio: matching bits mean a save finds its sites where it left them.
    const EarthlikeSurface surface({.seed = Seed{7}});
    u64 hash = 0;
    const std::vector<PlacedSite> sites = *placeSites(surface, mission());
    for (const PlacedSite& site : sites)
        for (const f64 v : {site.direction.x, site.direction.y, site.direction.z, site.elevation, site.heading})
            hash = mix64(hash ^ std::bit_cast<u64>(v));
    CHECK(hash == 0xD5FEAB4E1724AD47ull);
}

TEST_CASE("sites: a landing area with a view has something standing to the north") {
    const EarthlikeSurface surface({.seed = Seed{7}});
    auto wanted = mission();
    wanted[0].view = true;
    auto result = placeSites(surface, wanted);
    REQUIRE(result.ok());
    const std::vector<PlacedSite> sites = *result;
    REQUIRE(sites.size() == wanted.size());
    CHECK(sites[0].heading == 0.0);

    // The highest the ground rises above the level, seen from the pad towards the north.
    const PlacedSite& home = sites[0];
    const TangentFrame f = tangentFrame(home.direction);
    const f64 radius = surface.desc().radius;
    f64 highest = -1.0;
    for (const f64 aside : {-0.4, -0.2, 0.0, 0.2, 0.4})
        for (f64 away = 200.0; away < 8000.0; away += 200.0) {
            const dvec3 d = unit(home.direction + (f.north + f.east * aside) * (away / radius));
            highest = std::max(highest, (surface.elevation(d, 30.0) - home.elevation - 8.0) / away);
        }
    CHECK(highest > 0.06);

    // Saves find their sites again, with GCC and Visual Studio alike.
    u64 hash = 0;
    for (const PlacedSite& site : sites)
        for (const f64 v : {site.direction.x, site.direction.y, site.direction.z, site.elevation, site.heading})
            hash = mix64(hash ^ std::bit_cast<u64>(v));
    CHECK(hash == 0xB81D20D5CD13645Eull);
}
