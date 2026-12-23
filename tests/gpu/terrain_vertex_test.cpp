#include "compute_fixture.h"
#include "render/terrain_renderer.h"
#include "terrain/patch_mesher.h"

using namespace exo;

namespace {
struct Case {
    shader::TerrainView view;
    shader::TerrainInstance terrain;
    shader::TerrainGpuVertex vertex;
    u32 index;
    f32 distance, elevation;
};
struct Answer {
    f32 morph;
    vec3 local, normal;
};
} // namespace

TEST_CASE("terrain vertices: the shader blends like terrain::morphFactor") {
    static_assert(sizeof(shader::TerrainGpuVertex) == 28);
    test::ComputeFixture gpu;
    Random random(Seed{3}.child("morph cases"));
    constexpr u32 kCells = 8;
    std::vector<Case> cases;
    std::vector<f32> expected;
    for (int n = 0; n < 4000; ++n) {
        terrain::MorphFrame frame;
        frame.planetRadius = 1.5e6;
        frame.lodRadius = 1.5e6 - 3000.0;
        frame.cameraRadius = 1.5e6 + std::exp(random.range(0.0, 12.0));
        frame.clearance = random.range(0.0, 50.0);
        terrain::DrawnPatch patch;
        patch.id.level = static_cast<u8>(random.below(4)); // sometimes 0, which never blends
        patch.morphEnd = patch.id.level ? static_cast<f32>(std::exp(random.range(3.0, 13.0))) : 0.0f;
        patch.morphStart = patch.morphEnd * 0.75f;
        const auto clamp = [&] {
            // Multiples of 1/255, because that is how the limits are stored.
            return terrain::MorphClamp{static_cast<f32>(random.below(256)) / 255.0f, random.below(4) ? 1.0f : 0.0f};
        };
        const auto ordered = [&] {
            terrain::MorphClamp c = clamp();
            if (c.hi == 0.0f) c.lo = 0.0f;
            return c;
        };
        patch.interior = ordered();
        for (auto& c : patch.edges) c = ordered();
        for (auto& c : patch.corners) c = ordered();

        Case c{};
        c.index = random.below(terrain::patchVertexCount(kCells));
        c.elevation = static_cast<f32>(random.range(-3000.0, 4000.0));
        const f64 lowest = std::abs(frame.cameraRadius - frame.planetRadius - c.elevation);
        c.distance = static_cast<f32>(lowest + random.range(0.0, 2.0) * std::max(f64{patch.morphEnd}, 1.0));
        c.view.cameraElevation = static_cast<f32>(frame.cameraRadius - frame.planetRadius);
        c.view.planetRadius = static_cast<f32>(frame.planetRadius);
        c.view.lodScale = static_cast<f32>(frame.lodRadius / frame.cameraRadius * frame.lodRadius);
        c.view.clearance = static_cast<f32>(frame.clearance);
        c.view.cells = kCells;
        c.terrain.morphStart = patch.morphStart;
        c.terrain.morphEnd = patch.morphEnd;
        render::packMorphLimits(patch, c.terrain.morphLimits);
        cases.push_back(c);
        const uvec2 p = terrain::gridPoint(c.index, kCells);
        expected.push_back(terrain::morphFactor(frame, patch, p.x, p.y, kCells, c.distance, c.elevation));
    }
    const auto answers = gpu.run<Answer>("tests/terrain_vertex.comp", std::span<const Case>(cases), cases.size(),
                                         static_cast<u32>(cases.size() + 63) / 64);
    f32 worst = 0.0f;
    u32 blending = 0;
    for (size_t i = 0; i < cases.size(); ++i) {
        worst = std::max(worst, std::abs(answers[i].morph - expected[i]));
        blending += expected[i] > 0.0f && expected[i] < 1.0f;
    }
    CHECK(blending > 500); // the cases really exercise the blend
    CHECK(worst < 1e-3f);
}

TEST_CASE("terrain vertices: unpacking returns the patch") {
    test::ComputeFixture gpu;
    Random random(Seed{4}.child("vertices"));
    const auto direction = [&] {
        return glm::normalize(vec3(random.range(-1, 1), random.range(-1, 1), random.range(-1, 1)));
    };
    TerrainPatch patch;
    patch.minElevation = -100.0f;
    patch.maxElevation = 900.0f;
    for (int n = 0; n < 500; ++n) {
        TerrainVertex v{};
        v.position = direction() * static_cast<f32>(random.range(0, 5000));
        v.normal = direction();
        v.morphOffset = direction() * static_cast<f32>(random.range(0, 30));
        v.morphNormal = direction();
        v.elevation = static_cast<f32>(random.range(-100, 900));
        v.weights[0] = 255;
        patch.vertices.push_back(v);
    }
    const auto packed = render::packTerrainPatch(patch);
    for (const f32 blend : {0.0f, 1.0f}) {
        terrain::DrawnPatch drawn;
        drawn.id.level = 1;
        drawn.interior = {blend, blend};
        drawn.edges.fill({blend, blend});
        drawn.corners.fill({blend, blend});
        std::vector<Case> cases;
        for (u32 i = 0; i < patch.vertices.size(); ++i) {
            Case c{};
            c.view.planetRadius = 1e6f;
            c.view.cells = 8;
            c.terrain.morphEnd = 1.0f;
            c.terrain.positionScale = packed.positionScale;
            c.terrain.morphScale = packed.morphScale;
            c.terrain.elevationMin = packed.elevationMin;
            c.terrain.elevationRange = packed.elevationRange;
            render::packMorphLimits(drawn, c.terrain.morphLimits);
            c.vertex = packed.vertices[i];
            c.index = i % 100;
            cases.push_back(c);
        }
        const auto answers =
            gpu.run<Answer>("tests/terrain_vertex.comp", std::span<const Case>(cases), cases.size(), 8);
        f32 worstPosition = 0.0f, worstNormal = 0.0f;
        for (size_t i = 0; i < cases.size(); ++i) {
            const TerrainVertex& v = patch.vertices[i];
            worstPosition =
                std::max(worstPosition, glm::distance(answers[i].local, v.position + v.morphOffset * blend));
            worstNormal = std::max(worstNormal, glm::distance(answers[i].normal, blend > 0 ? v.morphNormal : v.normal));
        }
        CHECK(worstPosition < 5000.0f / 32767.0f); // under one storage step
        CHECK(worstNormal < 2e-4f);
    }
}
