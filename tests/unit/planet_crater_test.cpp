#include "core/config.h"
#include "planet/crater_surface.h"
#include "terrain/patch_mesher.h"

#include <doctest.h>

#include <cmath>
#include <memory>
#include <vector>

using namespace exo;
using namespace exo::planet;

namespace {
PlanetDesc moon(u64 seed) {
    PlanetDesc d;
    d.seed = {seed};
    d.radius = 300e3;
    d.maxElevation = 3600.0;
    d.minElevation = -3600.0;
    d.surfaceGravity = 1.6;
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

TEST_CASE("moon: airless, within its limits, cratered and the same every time") {
    const CraterSurface a(moon(1)), b(moon(1)), other(moon(2));
    CHECK_FALSE(a.desc().hasOcean);
    CHECK(a.desc().atmosphereHeight == 0.0);
    f64 lowest = 0.0, highest = 0.0, difference = 0.0;
    int ejecta = 0;
    for (const dvec3& d : spread(4000)) {
        const SurfaceSample s = a.sample(d, 0.0);
        CHECK(s.elevation == b.elevation(d, 0.0));
        CHECK(s.elevation >= a.desc().minElevation);
        CHECK(s.elevation <= a.desc().maxElevation);
        CHECK(s.waterElevation < s.elevation);
        CHECK(s.weights[0] + s.weights[1] == doctest::Approx(1.0));
        CHECK(std::abs(glm::dot(s.slope, d)) < 1e-9);
        lowest = std::min(lowest, s.elevation);
        highest = std::max(highest, s.elevation);
        difference += std::abs(s.elevation - other.elevation(d, 0.0));
        if (s.biomes[0] == 1) ++ejecta;
    }
    CHECK(lowest < -500.0);
    CHECK(highest > 200.0);
    CHECK(difference / 4000.0 > 50.0);
    CHECK(ejecta > 40);
    CHECK(ejecta < 2000);
}

TEST_CASE("moon: the slope is the gradient of the ground, which has no cliffs") {
    const CraterSurface surface(moon(1));
    const f64 step = 0.01; // metres
    for (const dvec3& d : spread(500)) {
        const TangentFrame t = tangentFrame(d);
        const SurfaceSample s = surface.sample(d, 0.0);
        for (const dvec3& along : {t.east, t.north}) {
            const f64 ahead = surface.elevation(glm::normalize(d * 300e3 + along * step), 0.0);
            const f64 behind = surface.elevation(glm::normalize(d * 300e3 - along * step), 0.0);
            CHECK(std::abs((ahead - behind) / (2.0 * step) - glm::dot(s.slope, along)) < 0.02);
        }
    }
}

TEST_CASE("moon: fine detail fades out without moving the broad ground") {
    const CraterSurface surface(moon(1));
    f64 total = 0.0;
    for (const dvec3& d : spread(1000)) total += std::abs(surface.elevation(d, 0.0) - surface.elevation(d, 50.0));
    CHECK(total / 1000.0 < 5.0);
}

TEST_CASE("moon: the terrain mesher builds patches of it") {
    const auto surface = std::make_shared<CraterSurface>(moon(1));
    const terrain::PatchMesher mesher(*surface, {64}, std::vector<f64>(8, 1.0));
    const auto patch = mesher.build(PatchId{}, 0, CancelToken{});
    REQUIRE(patch);
    CHECK(patch->vertices.size() == terrain::patchVertexCount(64));
}
