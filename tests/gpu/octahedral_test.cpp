#include "compute_fixture.h"
#include "core/random.h"
#include "render/mesh_pool.h"

using namespace exo;

TEST_CASE("gpu: normals unpack as on the CPU, in all eight octants") {
    Random random(Seed{1}.child("normals"));
    std::vector<vec3> normals;
    std::vector<u32> packed;
    while (normals.size() < 1000) {
        const vec3 v(random.range(-1, 1), random.range(-1, 1), random.range(-1, 1));
        if (glm::length(v) < 0.1f || glm::length(v) > 1.0f) continue;
        normals.push_back(glm::normalize(v));
        packed.push_back(render::packOctahedral(normals.back()));
    }
    test::ComputeFixture gpu;
    const auto out = gpu.run<vec3>("tests/octahedral.comp", std::span<const u32>(packed), packed.size(), 16);
    f32 worst = 0;
    for (size_t i = 0; i < normals.size(); ++i) worst = std::max(worst, glm::distance(out[i], normals[i]));
    CHECK(worst < 1e-4f);
}
