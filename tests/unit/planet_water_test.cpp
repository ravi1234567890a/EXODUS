// Rivers, lakes and their valleys, as other systems see them.
#include "planet/earthlike.h"

#include <doctest.h>

#include <algorithm>
#include <bit>
#include <cmath>
#include <vector>

using namespace exo;
using namespace exo::planet;

namespace {

const EarthlikeSurface& demo() {
    static const EarthlikeSurface surface({.seed = Seed{42}.child("planet")});
    return surface;
}

dvec3 unit(const dvec3& v) { return v / std::sqrt(glm::dot(v, v)); }

// Points within a few kilometres of a river or a lake, where the water code is at work.
std::vector<dvec3> nearWater(int count, u64 seed) {
    Random random(Seed{seed});
    const auto reaches = demo().water().reaches();
    std::vector<dvec3> points;
    points.reserve(count);
    while (static_cast<int>(points.size()) < count) {
        const auto& r = reaches[random.below(static_cast<u32>(reaches.size()))];
        if (!r.lake && r.widthA == 0.0) continue;
        const f64 spread = r.lake ? r.widthA + 1500 : 1200;
        const dvec3 on = r.centre + (r.b - r.a) * random.range(-0.5, 0.5);
        const TangentFrame f = tangentFrame(unit(on));
        // One draw per statement: compilers differ in the order they evaluate the parts of an expression.
        const f64 east = random.range(-spread, spread);
        const f64 north = random.range(-spread, spread);
        points.push_back(unit(on + f.east * east + f.north * north));
    }
    return points;
}

dvec3 step(const dvec3& direction, const dvec3& tangent, f64 metres) {
    return unit(direction + tangent * (metres / demo().desc().radius));
}

bool wet(const SurfaceSample& s) { return s.waterElevation > s.elevation; }

} // namespace

TEST_CASE("water: a surface that says nothing about water is dry") {
    CHECK(SurfaceSample{}.waterElevation < -1e8);
}

TEST_CASE("water: rivers never run uphill") {
    int rivers = 0, lakes = 0;
    for (const auto& r : demo().water().reaches()) {
        CHECK(r.levelA >= r.levelB);
        CHECK(r.levelB >= 0.0);
        rivers += !r.lake && r.widthA > 0.0;
        lakes += r.lake;
    }
    CHECK(rivers > 500);
    CHECK(lakes > 100);
}

TEST_CASE("water: rivers and lakes cover a small part of the land, and the sea stays at sea level") {
    Random random(Seed{21});
    int land = 0, fresh = 0, sea = 0, level = 0;
    for (int i = 0; i < 60000; ++i) {
        dvec3 d{0.0};
        d.x = random.range(-1, 1);
        d.y = random.range(-1, 1);
        d.z = random.range(-1, 1);
        const SurfaceSample s = demo().sample(unit(d), 0);
        if (s.elevation > 0.0) {
            ++land;
            fresh += wet(s);
        } else if (s.elevation < -200.0) {
            ++sea;
            level += s.waterElevation == 0.0;
        }
    }
    CHECK(fresh > land / 200);
    CHECK(fresh < land / 15);
    CHECK(level > sea * 99 / 100);
}

TEST_CASE("water: no wall of water stands beside a river or a lake") {
    // Where wet ground meets dry ground, the dry ground must be as high as the water.
    int shores = 0;
    f64 worst = 0;
    Random random(Seed{22});
    for (const dvec3& start : nearWater(600, 23)) {
        const TangentFrame f = tangentFrame(start);
        const f64 a = random.range(-1, 1);
        const dvec3 heading = unit(f.east * a + f.north * (1.0 - std::fabs(a)));
        SurfaceSample before = demo().sample(start, 0);
        for (int i = 1; i <= 300; ++i) {
            const SurfaceSample s = demo().sample(step(start, heading, 5.0 * i), 0);
            if (wet(s) != wet(before)) {
                const SurfaceSample& under = wet(s) ? s : before;
                const SurfaceSample& dry = wet(s) ? before : s;
                if (under.waterElevation > 0.5) {
                    ++shores;
                    worst = std::max(worst, under.waterElevation - dry.elevation);
                }
            }
            before = s;
        }
    }
    CHECK(shores > 150);
    CHECK(worst < 3.0); // metres, over a step of 5
}

TEST_CASE("water: the ground beside water has its true slope and no cliffs out of nowhere") {
    for (const f64 cutoff : {0.0, 90.0, 1500.0, 5000.0}) {
        const f64 h = cutoff > 1000 ? 0.5 : 0.01;
        int poor = 0, total = 0;
        for (const dvec3& d : nearWater(3000, 24)) {
            const TangentFrame f = tangentFrame(d);
            const SurfaceSample s = demo().sample(d, cutoff);
            for (const dvec3& t : {f.east, f.north}) {
                const f64 numeric =
                    (demo().elevation(step(d, t, h), cutoff) - demo().elevation(step(d, t, -h), cutoff)) / (2 * h);
                // Valley walls meet in sharp ridges, where a difference straddles two slopes.
                poor += std::fabs(numeric - glm::dot(s.slope, t)) / (1.0 + std::fabs(numeric)) > 2e-3;
                ++total;
            }
        }
        CAPTURE(cutoff);
        CHECK(poor <= total / 500);
    }
}

TEST_CASE("water: ground and water are continuous") {
    f64 ground = 0, water = 0;
    for (const dvec3& d : nearWater(8000, 25)) {
        const SurfaceSample a = demo().sample(d, 0);
        const SurfaceSample b = demo().sample(step(d, tangentFrame(d).east, 0.01), 0);
        ground = std::max(ground, std::fabs(a.elevation - b.elevation));
        water = std::max(water, std::fabs(a.waterElevation - b.waterElevation));
    }
    CHECK(ground < 0.2); // metres over 1 cm
    CHECK(water < 0.5);
}

TEST_CASE("water: batches and single samples agree near water") {
    const std::vector<dvec3> points = nearWater(503, 26);
    std::vector<SurfaceSample> batch(points.size());
    std::vector<f64> heights(points.size());
    demo().sampleBatch(points, 8.0, batch);
    demo().elevations(points, 8.0, heights);
    std::vector<f64> ground(points.size()), water(points.size());
    demo().elevationsAndWater(points, 8.0, ground, water);
    for (size_t i = 0; i < points.size(); ++i) {
        const SurfaceSample s = demo().sample(points[i], 8.0);
        CHECK(s.elevation == batch[i].elevation);
        CHECK(s.elevation == heights[i]);
        CHECK(s.waterElevation == batch[i].waterElevation);
        CHECK(s.elevation == ground[i]);
        CHECK(s.waterElevation == water[i]);
    }
}

TEST_CASE("water: the same rivers everywhere") {
    // CI runs this with GCC and Visual Studio: matching bits here mean both drain the planet the same way.
    u64 hash = 0;
    for (const dvec3& d : nearWater(400, 27)) {
        const SurfaceSample s = demo().sample(d, 0);
        hash = mix64(hash ^ std::bit_cast<u64>(s.elevation));
        hash = mix64(hash ^ std::bit_cast<u64>(s.waterElevation));
    }
    CHECK(hash == 0x87351C6D65B4C7B3ull);
}
