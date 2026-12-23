// shaders/noise.glsl against engine/noise. Lattice hashes must match exactly; values are 32-bit float on the GPU.
#include "compute_fixture.h"
#include "noise/fractal.h"
#include "noise/simplex.h"

#include <algorithm>
#include <cmath>

using namespace exo;
using namespace exo::noise;

namespace {

dvec3 randomPoint(Random& random, f64 extent) {
    dvec3 p{0.0};
    p.x = random.range(-extent, extent);
    p.y = random.range(-extent, extent);
    p.z = random.range(-extent, extent);
    return p;
}

// Largest differences allowed. Measured on Mesa's software driver: 4.0e-7 and 2.6e-6 for one evaluation, 1.3e-6 and
// 6.6e-8 for the fractal. The margins leave room for how real GPUs round normalize().
constexpr f64 kValueBound = 4e-6, kGradientBound = 3e-5;            // noise is within +-1; gradient per lattice unit
constexpr f64 kFractalValueBound = 1e-5, kFractalSlopeBound = 1e-6; // RMS 1; gradient per metre

} // namespace

TEST_CASE("gpu: simplex noise has the CPU's exact hashes, and its values to within float rounding") {
    struct Point {
        LatticePoint at;
        LatticeSeed seed;
    };
    struct Result {
        u32 a, b;
        vec4 noise;
    };
    Random random(Seed{21});
    std::vector<dvec3> positions;
    std::vector<Point> points;
    for (int i = 0; i < 20000; ++i) {
        // Up to 100 million cells from the origin, where one float vector could not even tell cells apart.
        positions.push_back(randomPoint(random, i % 2 ? 100.0 : 1e8));
        points.push_back({toLattice(positions.back()), prepareSeed(Seed{random.nextU64()})});
    }
    test::ComputeFixture gpu;
    const auto out = gpu.run<Result>("tests/noise_simplex.comp", std::span<const Point>(points), points.size(), 313);

    int wrongHashes = 0;
    f64 value = 0, gradient = 0;
    for (size_t i = 0; i < points.size(); ++i) {
        const auto& [at, seed] = points[i];
        const Hash2 h = hashCell(seed, at.cell.x, at.cell.y, at.cell.z);
        wrongHashes += h.a != out[i].a || h.b != out[i].b;
        const Jet n = simplex3(positions[i], seed);
        value = std::max(value, std::fabs(n.value - out[i].noise.x));
        gradient = std::max(gradient, glm::length(n.gradient - dvec3(out[i].noise.y, out[i].noise.z, out[i].noise.w)));
    }
    MESSAGE("largest error: value ", value, ", gradient ", gradient);
    CHECK(wrongHashes == 0);
    CHECK(value < kValueBound);
    CHECK(gradient < kGradientBound);
}

TEST_CASE("gpu: a fractal around an origin on a planet matches the CPU") {
    struct Item {
        vec3 local;
        LatticeOctave octaves[8];
    };
    const Fractal fractal({640, 8}, Seed{22});
    Random random(Seed{23});
    std::vector<Item> items(4000);
    std::vector<dvec3> positions;
    for (Item& item : items) {
        const dvec3 origin = randomPoint(random, 1.5e6);
        const dvec3 local = randomPoint(random, 60); // a patch around the origin
        item.local = vec3(local);
        CHECK(fractal.octavesAt(origin, 8.0, item.octaves) == 7); // the 5 m octave is faded out
        positions.push_back(origin + dvec3(item.local));
    }
    test::ComputeFixture gpu;
    const auto out = gpu.run<vec4>("tests/noise_fbm.comp", std::span<const Item>(items), items.size(), 63);
    f64 value = 0, gradient = 0;
    for (size_t i = 0; i < items.size(); ++i) {
        const Jet n = fractal.fbm(positions[i], 8.0);
        value = std::max(value, std::fabs(n.value - out[i].x));
        gradient = std::max(gradient, glm::length(n.gradient - dvec3(out[i].y, out[i].z, out[i].w)));
    }
    MESSAGE("largest error: value ", value, ", gradient per metre ", gradient);
    CHECK(value < kFractalValueBound);
    CHECK(gradient < kFractalSlopeBound);
}
