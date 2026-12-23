#include "compute_fixture.h"
#include "core/random.h"
#include "terrain/water.h"

using namespace exo;

TEST_CASE("gpu: water vertices move as on the CPU") {
    struct Case { // as in shaders/tests/water_waves.comp
        shader::WaterWaves waves;
        vec3 wrappedOrigin, origin, position, morphOffset, parentStep;
        f32 depth;
        vec2 parentDepths;
        f32 spacing, morph;
    };
    static_assert(sizeof(Case) == 320);
    Random random(Seed{9}.child("water cases"));
    const auto range = [&](f64 a, f64 b) { return static_cast<f32>(random.range(a, b)); };
    const auto vector = [&](f64 size) { return vec3(range(-size, size), range(-size, size), range(-size, size)); };
    std::vector<Case> cases(640);
    for (size_t i = 0; i < cases.size(); ++i) {
        Case& c = cases[i];
        const dvec3 origin = glm::normalize(dvec3(vector(1))) * 1.5e6;
        c.waves = terrain::waterWaves(static_cast<f64>(i) * 7.3, 9.81);
        c.wrappedOrigin = terrain::waterWrap(origin);
        c.origin = vec3(origin);
        c.position = vector(20);
        c.morphOffset = vector(0.01);
        c.parentStep = vector(1);
        c.depth = range(-1, 20);
        c.parentDepths = vec2(range(-1, 20), range(-1, 20));
        c.spacing = i % 4 == 0 ? 0.0f : range(0.5, 20);
        c.morph = i % 2 == 0 ? 0.0f : range(0, 1);
    }

    struct Result {
        vec3 offset, normal;
    };
    test::ComputeFixture gpu;
    const auto out = gpu.run<Result>("tests/water_waves.comp", std::span<const Case>(cases), cases.size(), 10);
    f32 worstOffset = 0, worstNormal = 0;
    for (size_t i = 0; i < cases.size(); ++i) {
        const Case& c = cases[i];
        terrain::WaterVertex v;
        v.position = c.position;
        v.morphOffset = c.morphOffset;
        v.parentStep = c.parentStep;
        v.waveDepth = c.depth;
        v.parentWaveDepths[0] = c.parentDepths.x;
        v.parentWaveDepths[1] = c.parentDepths.y;
        const auto cpu = terrain::waterVertexShape(c.waves, c.wrappedOrigin, c.origin, v, c.spacing, c.morph);
        worstOffset = std::max(worstOffset, glm::distance(out[i].offset, cpu.offset));
        worstNormal = std::max(worstNormal, glm::distance(out[i].normal, cpu.normal));
    }
    MESSAGE("shader against CPU: offset ", worstOffset, " m, normal ", worstNormal);
    CHECK(worstOffset < 2e-3f);
    CHECK(worstNormal < 2e-3f);
}
