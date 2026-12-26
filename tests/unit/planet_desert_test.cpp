#include "core/config.h"
#include "planet/desert_surface.h"
#include "scatter/rules.h"
#include "terrain/patch_mesher.h"

#include <doctest.h>

#include <array>
#include <cmath>
#include <memory>
#include <vector>

using namespace exo;
using namespace exo::planet;

namespace {
PlanetDesc desert(u64 seed) {
    PlanetDesc d;
    d.seed = {seed};
    d.radius = 1.1e6;
    d.maxElevation = 12000.0;
    d.minElevation = -12000.0;
    d.surfaceGravity = 4.5;
    d.atmosphereHeight = 35e3;
    return d;
}

std::vector<dvec3> spread(int count) {
    Random r(Seed{3});
    std::vector<dvec3> out;
    while (static_cast<int>(out.size()) < count) {
        const dvec3 p(r.range(-1, 1), r.range(-1, 1), r.range(-1, 1));
        if (glm::length(p) > 0.1 && glm::length(p) < 1.0) out.push_back(glm::normalize(p));
    }
    return out;
}
} // namespace

TEST_CASE("desert: dry, with air, within its limits, and every kind of ground") {
    const DesertSurface a(desert(1)), b(desert(1)), other(desert(2));
    CHECK_FALSE(a.desc().hasOcean);
    CHECK(a.desc().atmosphereHeight == 35e3);
    std::array<int, 4> strongest{};
    f64 difference = 0.0;
    for (const dvec3& d : spread(20000)) {
        const SurfaceSample s = a.sample(d, 0.0);
        CHECK(s.elevation == b.elevation(d, 0.0));
        CHECK(s.elevation >= a.desc().minElevation);
        CHECK(s.elevation <= a.desc().maxElevation);
        CHECK(s.waterElevation < s.elevation);
        CHECK(s.weights[0] + s.weights[1] + s.weights[2] + s.weights[3] == doctest::Approx(1.0));
        CHECK(s.weights[0] >= s.weights[1]);
        CHECK(std::abs(glm::dot(s.slope, d)) < 1e-9);
        difference += std::abs(s.elevation - other.elevation(d, 0.0));
        ++strongest[s.biomes[0]];
    }
    CHECK(difference / 20000.0 > 100.0);
    for (const int n : strongest) CHECK(n > 100);
}

TEST_CASE("desert: the slope is the gradient of the ground") {
    const DesertSurface surface(desert(1));
    const f64 step = 0.01; // metres
    for (const dvec3& d : spread(2000)) {
        const TangentFrame t = tangentFrame(d);
        const SurfaceSample s = surface.sample(d, 0.0);
        for (const dvec3& along : {t.east, t.north}) {
            const f64 ahead = surface.elevation(glm::normalize(d * 1.1e6 + along * step), 0.0);
            const f64 behind = surface.elevation(glm::normalize(d * 1.1e6 - along * step), 0.0);
            CHECK(std::abs((ahead - behind) / (2.0 * step) - glm::dot(s.slope, along)) < 0.05);
        }
    }
}

TEST_CASE("desert: fine detail fades out without moving the broad ground") {
    const DesertSurface surface(desert(1));
    f64 total = 0.0;
    for (const dvec3& d : spread(2000)) total += std::abs(surface.elevation(d, 0.0) - surface.elevation(d, 50.0));
    CHECK(total / 2000.0 < 5.0);
}

TEST_CASE("desert: the terrain mesher builds patches of it") {
    const auto surface = std::make_shared<DesertSurface>(desert(1));
    const terrain::PatchMesher mesher(*surface, {64}, std::vector<f64>(8, 1.0));
    const auto patch = mesher.build(PatchId{}, 0, CancelToken{});
    REQUIRE(patch);
    CHECK(patch->vertices.size() == terrain::patchVertexCount(64));
}

TEST_CASE("desert: its loose rock is read with its own biome names") {
    auto rules = scatter::Rules::load(EXO_GAME_DATA_DIR "/../../assets/scatter/desert.scatter", kDesertBiomeNames);
    REQUIRE_MESSAGE(rules.ok(), rules.error());
    CHECK(rules->kinds.size() == 4);
}
