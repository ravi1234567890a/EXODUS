// The Earth-like planet as other systems see it: bounds, gradients, continuity, climate, biomes and determinism.
#include "planet/earthlike.h"

#include <doctest.h>

#include <algorithm>
#include <bit>
#include <cmath>
#include <thread>
#include <vector>

using namespace exo;
using namespace exo::planet;

namespace {

const EarthlikeSurface& demo() {
    static const EarthlikeSurface surface({.seed = Seed{42}.child("planet")});
    return surface;
}

dvec3 randomDirection(Random& random) {
    for (;;) {
        dvec3 d{0.0};
        d.x = random.range(-1, 1);
        d.y = random.range(-1, 1);
        d.z = random.range(-1, 1);
        const f64 lengthSquared = glm::dot(d, d);
        if (lengthSquared < 1.0 && lengthSquared > 0.01) return d / std::sqrt(lengthSquared);
    }
}

dvec3 step(const dvec3& direction, const dvec3& tangent, f64 metres) {
    return glm::normalize(direction + tangent * (metres / demo().desc().radius));
}

u64 digest(const SurfaceSample& s, u64 hash) {
    const auto add = [&hash](u64 bits) { hash = mix64(hash ^ bits); };
    add(std::bit_cast<u64>(s.elevation));
    for (const f64 v : {s.slope.x, s.slope.y, s.slope.z}) add(std::bit_cast<u64>(v));
    add(std::bit_cast<u32>(s.temperature));
    add(std::bit_cast<u32>(s.moisture));
    for (int i = 0; i < 4; ++i) {
        add(s.biomes[i]);
        add(std::bit_cast<u32>(s.weights[i]));
    }
    return hash;
}

} // namespace

TEST_CASE("planet: elevation stays inside the promised bounds, at every level of detail") {
    f64 lowest = 0, highest = 0;
    for (u64 planet = 0; planet < 6; ++planet) {
        const EarthlikeSurface surface({.seed = Seed{7}.child("planet", planet)});
        Random random(Seed{planet});
        for (int i = 0; i < 8000; ++i) {
            const f64 e = surface.elevation(randomDirection(random), i % 2 ? 0.0 : random.range(1, 1e5));
            lowest = std::min(lowest, e);
            highest = std::max(highest, e);
        }
        CHECK(lowest > surface.desc().minElevation);
        CHECK(highest < surface.desc().maxElevation);
    }
    CHECK(highest > 3500); // real mountains
    CHECK(lowest < -3500); // real ocean basins
}

TEST_CASE("planet: slope is the true gradient of the band-limited elevation") {
    // Terrain normals come from this, so it must hold through every warp, ridge, mask and cutoff.
    Random random(Seed{11});
    for (const f64 cutoff : {0.0, 7.0, 90.0, 1500.0, 40000.0}) {
        const f64 h = cutoff > 1000 ? 0.5 : 0.01;
        f64 worst = 0;
        for (int i = 0; i < 6000; ++i) {
            const dvec3 d = randomDirection(random);
            const TangentFrame f = tangentFrame(d);
            const SurfaceSample s = demo().sample(d, cutoff);
            for (const dvec3& t : {f.east, f.north}) {
                const f64 numeric =
                    (demo().elevation(step(d, t, h), cutoff) - demo().elevation(step(d, t, -h), cutoff)) / (2 * h);
                worst = std::max(worst, std::fabs(numeric - glm::dot(s.slope, t)) / (1.0 + std::fabs(numeric)));
            }
            CHECK(std::fabs(glm::dot(s.slope, d)) < 1e-9);
        }
        CAPTURE(cutoff);
        CHECK(worst < 2e-3);
    }
}

TEST_CASE("planet: detail fades continuously with the cutoff") {
    Random random(Seed{12});
    f64 worst = 0;
    for (int i = 0; i < 20000; ++i) {
        const dvec3 d = randomDirection(random);
        const f64 cutoff = 2.0 * static_cast<f64>(1u << random.below(16));
        worst =
            std::max(worst, std::fabs(demo().elevation(d, cutoff * 0.99999) - demo().elevation(d, cutoff * 1.00001)));
    }
    CHECK(worst < 1.0); // metres
}

TEST_CASE("planet: poles and cube-face borders are ordinary ground") {
    const dvec3 e = glm::normalize(dvec3(1, 1, 0)), c = glm::normalize(dvec3(1, 1, 1));
    for (const dvec3& d : {dvec3(0, 1, 0), dvec3(0, -1, 0), dvec3(1, 0, 0), dvec3(0, 0, -1), e, c}) {
        const TangentFrame f = tangentFrame(d);
        const SurfaceSample s = demo().sample(d, 0);
        CHECK(std::isfinite(s.elevation));
        for (int i = 0; i < 16; ++i) {
            const f64 a = i / 15.0;
            const dvec3 near = step(d, f.east * a + f.north * (1 - a), 0.001);
            const SurfaceSample n = demo().sample(near, 0);
            CHECK(std::fabs(n.elevation - s.elevation) < 0.01);
            CHECK(glm::length(n.slope - s.slope) < 0.02);
        }
    }
}

TEST_CASE("planet: ocean covers the requested share for any seed") {
    for (u64 planet = 0; planet < 5; ++planet) {
        const f64 wanted = 0.3 + 0.1 * static_cast<f64>(planet);
        const EarthlikeSurface surface({.seed = Seed{100}.child("planet", planet), .oceanFraction = wanted});
        Random random(Seed{planet});
        int ocean = 0;
        constexpr int kSamples = 8000;
        for (int i = 0; i < kSamples; ++i) ocean += surface.elevation(randomDirection(random), 500) < 0;
        CHECK(std::fabs(ocean / f64(kSamples) - wanted) < 0.03);
    }
}

TEST_CASE("planet: climate follows latitude and altitude, and every biome occurs") {
    f64 share[kBiomeCount] = {};
    f64 warm = 0, cold = 0;
    int warmCount = 0, coldCount = 0;
    for (u64 planet = 0; planet < 3; ++planet) {
        const EarthlikeSurface surface({.seed = Seed{200}.child("planet", planet)});
        Random random(Seed{planet});
        for (int i = 0; i < 20000; ++i) {
            const dvec3 d = randomDirection(random);
            const SurfaceSample s = surface.sample(d, 0);
            CHECK(s.temperature > 180);
            CHECK(s.temperature < 330);
            CHECK(s.moisture >= 0);
            CHECK(s.moisture <= 1);
            f32 total = 0;
            for (int k = 0; k < 4; ++k) {
                CHECK(s.weights[k] >= 0);
                if (k) CHECK(s.weights[k] <= s.weights[k - 1]);
                total += s.weights[k];
                share[s.biomes[k]] += s.weights[k];
            }
            CHECK(std::fabs(total - 1.0f) < 1e-5f);
            if (std::fabs(d.y) < 0.2) warm += s.temperature, ++warmCount;
            if (std::fabs(d.y) > 0.9) cold += s.temperature, ++coldCount;
        }
    }
    CHECK(warm / warmCount > cold / coldCount + 25);
    for (int b = 0; b < kBiomeCount; ++b) {
        CAPTURE(biomeName(static_cast<Biome>(b)));
        CHECK(share[b] > 20); // of 60,000 samples
    }
}

TEST_CASE("planet: biomes blend instead of switching") {
    // Follow each biome's share of the four stored weights over tiny steps: it may never jump, also when the set of
    // four changes.
    Random random(Seed{13});
    f32 worst = 0;
    for (int i = 0; i < 40000; ++i) {
        BiomeInputs a;
        a.elevation = random.range(-20, 40);
        a.temperature = random.range(250, 300);
        a.moisture = random.range(0, 1);
        a.steepness = random.range(0, 1.5);
        a.mountain = random.range(0, 1);
        a.volcanic = random.range(0, 1);
        a.saltBasin = random.range(0, 1);
        a.footprint = i % 2 ? 0.0 : random.range(0, 5000);
        BiomeInputs b = a;
        b.elevation += 1e-4;
        b.temperature += 1e-4;
        b.moisture += 1e-6;
        b.steepness += 1e-6;
        f32 difference[kBiomeCount] = {};
        for (const auto& [in, sign] : {std::pair{a, 1.0f}, std::pair{b, -1.0f}}) {
            u8 biomes[4];
            f32 weights[4];
            strongestFour(classify(in), biomes, weights);
            for (int k = 0; k < 4; ++k) difference[biomes[k]] += sign * weights[k];
        }
        for (const f32 d : difference) worst = std::max(worst, std::fabs(d));
    }
    CHECK(worst < 1e-3f);
}

TEST_CASE("planet: from far away, narrow biomes fade instead of flickering") {
    // A coarse sample must carry about the share its ground really has: compare the planet's total beach and ocean at
    // vertex spacings from 1 to 50 km with the full-detail shares, and look for lone bright vertices.
    Random random(Seed{16});
    constexpr int kSamples = 30000;
    std::vector<dvec3> directions;
    for (int i = 0; i < kSamples; ++i) directions.push_back(randomDirection(random));
    const auto share = [&](Biome biome, f64 cutoff, f64& strongest) {
        f64 total = 0;
        strongest = 0;
        for (const dvec3& d : directions) {
            const f64 w = demo().biomes(d, cutoff).weight[static_cast<int>(biome)];
            total += w / kSamples;
            strongest = std::max(strongest, w);
        }
        return total;
    };
    f64 strongest = 0;
    const f64 beach = share(Biome::Beach, 0, strongest), ocean = share(Biome::OceanFloor, 0, strongest);
    for (const f64 cutoff : {2000.0, 20000.0, 100000.0}) {
        CAPTURE(cutoff);
        const f64 coarse = share(Biome::Beach, cutoff, strongest);
        CAPTURE(beach);
        CAPTURE(coarse);
        CAPTURE(strongest);
        CHECK(coarse < 2.0 * beach);
        if (cutoff >= 20000.0) CHECK(strongest < 0.35);
        CHECK(std::fabs(share(Biome::OceanFloor, cutoff, strongest) - ocean) < 0.02);
    }
}

TEST_CASE("planet: the same planet everywhere: exact bits, any thread, any order") {
    constexpr int kSamples = 4000;
    std::vector<dvec3> directions;
    Random random(Seed{14});
    for (int i = 0; i < kSamples; ++i) directions.push_back(randomDirection(random));
    const auto cutoff = [](int i) { return static_cast<f64>(i % 5) * 60.0; };

    std::vector<u64> forward(kSamples), threaded(kSamples);
    for (int i = 0; i < kSamples; ++i)
        forward[static_cast<std::size_t>(i)] =
            digest(demo().sample(directions[static_cast<std::size_t>(i)], cutoff(i)), 0);

    const EarthlikeSurface again({.seed = Seed{42}.child("planet")});
    std::vector<std::thread> workers;
    for (int w = 0; w < 4; ++w)
        workers.emplace_back([&, w] {
            for (int i = kSamples - 1 - w; i >= 0; i -= 4)
                threaded[static_cast<std::size_t>(i)] =
                    digest(again.sample(directions[static_cast<std::size_t>(i)], cutoff(i)), 0);
        });
    for (auto& w : workers) w.join();
    CHECK(forward == threaded);

    // Fixed forever once saves exist: a change here changes the generated world.
    u64 all = 0;
    for (const u64 d : forward) all = mix64(all ^ d);
    CHECK(all == 0x25371E1EA5F62A00ull);
}

TEST_CASE("planet: batches match single samples, however they are split, with and without AVX2") {
    std::vector<dvec3> directions;
    Random random(Seed{15});
    for (int i = 0; i < 500; ++i) {
        // Runs of close neighbours, as in a terrain patch, and lone points far apart.
        const dvec3 d = randomDirection(random);
        const f64 spacing = random.range(0.1, 3000);
        for (int n = 0; n < i % 12; ++n) directions.push_back(step(d, tangentFrame(d).east, n * spacing));
    }
    EarthlikeSurface portable({.seed = Seed{42}.child("planet")}), best({.seed = Seed{42}.child("planet")});
    portable.selectKernel(EarthlikeSurface::Kernel::Portable);
    if (!cpuHasAvx2()) MESSAGE("no AVX2 here: only the portable kernel was tested");

    int differences = 0;
    for (const f64 cutoff : {0.0, 30.0, 5000.0}) {
        std::vector<SurfaceSample> a(directions.size()), b(directions.size());
        portable.sampleBatch(directions, cutoff, a);
        std::vector<f64> heights(directions.size());
        best.elevations(directions, cutoff, heights);
        for (size_t at = 0; at < directions.size();) {
            const size_t count = std::min<size_t>(1 + random.below(20), directions.size() - at);
            best.sampleBatch(std::span(directions).subspan(at, count), cutoff, std::span(b).subspan(at, count));
            at += count;
        }
        for (size_t i = 0; i < directions.size(); ++i) {
            const u64 expected = digest(best.sample(directions[i], cutoff), 0);
            differences += digest(a[i], 0) != expected;
            differences += digest(b[i], 0) != expected;
            differences += std::bit_cast<u64>(heights[i]) != std::bit_cast<u64>(b[i].elevation);
        }
    }
    CHECK(differences == 0);
}

TEST_CASE("planet: exact elevations of the demonstration planet") {
    // CI runs this with GCC and Visual Studio: matching bits here mean both build the same world.
    struct Reference {
        dvec3 direction;
        f64 minWavelength;
        u64 bits;
    };
    const Reference references[] = {
        {{0, 1, 0}, 0, 0xC068039DB931ACD4ull},               // sea floor under the north pole
        {{-0.64, 0.6, 0.48}, 0, 0x406758CA6D9DB1BDull},      // grassland
        {{0.48, -0.64, 0.6}, 0, 0x407D0F49420C35C6ull},      // boreal forest
        {{0.8, 0.36, -0.48}, 0, 0x40873C529FD0A158ull},      // desert
        {{-0.48, 0.8, -0.36}, 0, 0x40850EC9FA9C3B86ull},     // tundra
        {{0.64, -0.6, -0.48}, 0, 0x401206B689E0D196ull},     // beach
        {{-0.64, 0.48, -0.6}, 0, 0x4094C1998AC68FCAull},     // volcanic
        {{0.8, 0.36, -0.48}, 1000, 0x40865B45DF75F70Full},   // desert, detail above 1 km only
        {{-0.64, 0.48, -0.6}, 50000, 0x40985D2011974F0Dull}, // volcanic, detail above 50 km only
    };
    for (const auto& r : references) {
        const f64 e = demo().elevation(r.direction, r.minWavelength);
        CAPTURE(e);
        CHECK(std::bit_cast<u64>(e) == r.bits);
    }
}
