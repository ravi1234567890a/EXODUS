#include "planet/earthlike.h"
#include "scatter/collected.h"
#include "scatter/streaming.h"
#include "scatter/visible.h"

#include <doctest.h>

#include <cstring>
#include <filesystem>
#include <map>
#include <set>

using namespace exo;
using namespace exo::scatter;

namespace {

// Flat ground of one biome everywhere.
class Plain final : public PlanetSurface {
public:
    explicit Plain(planet::Biome biome, u64 seed = 5) : m_biome(static_cast<u8>(biome)) {
        m_desc.seed = Seed{seed};
        m_desc.radius = 1.5e6;
    }
    const PlanetDesc& desc() const override { return m_desc; }
    f64 elevation(const dvec3&, f64) const override { return height; }
    SurfaceSample sample(const dvec3&, f64) const override {
        SurfaceSample s;
        s.elevation = height;
        s.waterElevation = water;
        s.biomes[0] = m_biome;
        s.moisture = 0.6f;
        return s;
    }
    f64 height = 10.0;
    f64 water = -1e9;

private:
    PlanetDesc m_desc;
    u8 m_biome;
};

Rules shipped() {
    const auto path = std::filesystem::path(__FILE__).parent_path() / "../../assets/scatter/earthlike.scatter";
    auto rules = Rules::load(path.string());
    REQUIRE_MESSAGE(rules.ok(), (rules.ok() ? std::string() : rules.error()));
    return *rules;
}

// A cell of the given level near the middle of face 4.
PatchId middle(u8 level, u32 offset = 0) { return {4, level, (1u << level) / 2 + offset, (1u << level) / 2}; }

bool same(const ScatterCell& a, const ScatterCell& b) {
    if (a.instances.size() != b.instances.size() || a.origin != b.origin) return false;
    for (size_t i = 0; i < a.instances.size(); ++i) {
        const Instance &x = a.instances[i], &y = b.instances[i];
        if (x.id != y.id || x.position != y.position || x.rotation != y.rotation || x.scale != y.scale ||
            x.kind != y.kind)
            return false;
    }
    return true;
}

class Immediate final : public streaming::Executor {
public:
    void submit(std::function<void()> work) override { work(); }
    void wait() override {}
    u32 workerCount() const override { return 64; }
};

} // namespace

TEST_CASE("scatter: the rule file loads, and mistakes in one are reported") {
    const Rules rules = shipped();
    CHECK(rules.kinds.size() == 10);
    for (const char* bad : {"[kind.x]\nrange = near\ndensity = 1", "[range.near]\nlevel=15\nenter=10\nexit=5\n"}) {
        const auto parsed = Rules::parse(*Config::parse(bad));
        CHECK_FALSE(parsed.ok());
    }
    const std::string ranges = "[range.near]\nlevel=15\nenter=1\nexit=2\n[range.middle]\nlevel=13\nenter=1\nexit=2\n"
                               "[range.far]\nlevel=11\nenter=1\nexit=2\n";
    CHECK(Rules::parse(*Config::parse(ranges + "[kind.x]\nrange=near\ndensity=1\nbiomes=desert:1")).ok());
    for (const char* kind : {"range=near\ndensity=1\nbiomes=swamp:1", "range=near\ndensity=0\nbiomes=desert:1",
                             "range=up\ndensity=1", "range=near\ndensity=1\ndensty=2"})
        CHECK_FALSE(Rules::parse(*Config::parse(ranges + "[kind.x]\n" + kind)).ok());
}

TEST_CASE("scatter: a cell is the same every time, and quality only thins cosmetic cover") {
    const Plain ground(planet::Biome::Grassland);
    const Placer placer(ground, shipped()), again(ground, shipped());
    const PatchId cell = middle(15);
    const auto full = placer.build(cell, Range::Near, false, 1.0f, {});
    CHECK(full->instances.size() > 50);
    CHECK(same(*full, *again.build(cell, Range::Near, false, 1.0f, {})));

    const auto half = placer.build(cell, Range::Near, false, 0.5f, {});
    CHECK(half->instances.size() < full->instances.size());
    CHECK(half->instances.size() > full->instances.size() / 4);
    std::map<u64, vec3> positions;
    for (const Instance& i : full->instances) positions[i.id] = i.position;
    CHECK(positions.size() == full->instances.size()); // ids are unique
    for (const Instance& i : half->instances) CHECK(positions.at(i.id) == i.position);

    const PatchId wide = middle(13);
    CHECK(same(*placer.build(wide, Range::Middle, true, 1.0f, {}), *placer.build(wide, Range::Middle, true, 0.0f, {})));

    const Plain other(planet::Biome::Grassland, 6);
    CHECK_FALSE(same(*full, *Placer(other, shipped()).build(cell, Range::Near, false, 1.0f, {})));
    CancelToken cancelled;
    cancelled.cancel();
    CHECK(placer.build(cell, Range::Near, false, 1.0f, cancelled) == nullptr);
}

TEST_CASE("scatter: density is per square metre, and objects stand on the ground inside their cell") {
    const Plain forest(planet::Biome::BorealForest);
    Rules rules = shipped();
    for (Kind& k : rules.kinds) k.clumpSize = 0;
    const Placer placer(forest, rules);
    // Middle of a face, and its corner, where cells are smaller.
    for (const PatchId cell : {middle(11), PatchId{4, 11, 0, 0}}) {
        const auto built = placer.build(cell, Range::Far, true, 1.0f, {});
        const f64 side = 1.0 / (1u << cell.level);
        const auto corner = [&](int i, int j) {
            return faceToDirection({cell.face, (cell.x + i) * side, (cell.y + j) * side}) * 1.5e6;
        };
        const f64 area = 0.5 * glm::length(glm::cross(corner(1, 1) - corner(0, 0), corner(0, 1) - corner(1, 0)));
        size_t pines = 0;
        for (const Instance& i : built->instances) {
            if (rules.kinds[i.kind].name != "pine_tree") continue;
            ++pines;
            const dvec3 position = built->origin + dvec3(i.position);
            CHECK(glm::length(position) - 1.5e6 == doctest::Approx(10.0).epsilon(0.02));
            const FacePoint p = directionToFace(glm::normalize(position));
            CHECK(p.face == cell.face);
            CHECK((p.s >= cell.x * side - 1e-6 && p.s <= (cell.x + 1) * side + 1e-6));
            // Upright: the model's +Y points away from the centre.
            CHECK(glm::dot(dvec3(i.rotation * vec3(0, 1, 0)), glm::normalize(position)) > 0.999);
        }
        CHECK(static_cast<f64>(pines) == doctest::Approx(2500 * area * 1e-6).epsilon(0.08));
        CHECK(built->instances.size() <= placer.mostInstances(cell, Range::Far, true));
    }
}

TEST_CASE("scatter: biome, height and slope limits hold") {
    Plain sea(planet::Biome::BorealForest);
    sea.height = -50.0;
    const Placer placer(sea, shipped());
    CHECK(placer.build(middle(11), Range::Far, true, 1.0f, {})->instances.empty()); // no trees under water
    Plain reef(planet::Biome::Rock); // where pebbles, rocks and boulders grow on land
    reef.height = -5.0;
    const Placer stones(reef, shipped());
    CHECK(stones.build(middle(15), Range::Near, false, 1.0f, {})->instances.empty());
    CHECK(stones.build(middle(13), Range::Middle, true, 1.0f, {})->instances.empty());
    CHECK(stones.build(middle(11), Range::Far, true, 1.0f, {})->instances.empty());
    const Plain ocean(planet::Biome::OceanFloor);
    CHECK(Placer(ocean, shipped()).build(middle(15), Range::Near, false, 1.0f, {})->instances.empty());
}

TEST_CASE("scatter: it works on the real planet, identically for the same seed") {
    planet::EarthlikeSurface first({.seed = Seed{2}}), second({.seed = Seed{2}});
    const Placer a(first, shipped()), b(second, shipped());
    size_t objects = 0;
    for (u8 face = 0; face < 6; ++face)
        for (u32 i = 0; i < 4; ++i) {
            const PatchId cell{face, 13, 1000 + i * 1700, 3000 + i * 900};
            const auto x = a.build(cell, Range::Middle, true, 1.0f, {});
            CHECK(same(*x, *b.build(cell, Range::Middle, true, 1.0f, {})));
            objects += x->instances.size();
        }
    CHECK(objects > 0);
}

TEST_CASE("scatter: cells stream around the camera, and collected objects stay gone") {
    const Plain ground(planet::Biome::TemperateForest);
    const auto placer = std::make_shared<Placer>(ground, shipped());
    Immediate executor;
    streaming::Scheduler scheduler(executor, {.maxAcceptedBytesPerUpdate = ~size_t{0}, .cacheUpdates = 2});
    ScatterStreamer streamer(scheduler, placer);
    CHECK(streamer.layers().size() == 3); // cover near, objects middle and far; no empty layers

    const dvec3 up = faceToDirection({4, 0.5, 0.5});
    const dvec3 start = up * (1.5e6 + 12.0);
    const auto settle = [&](const dvec3& camera) {
        for (int i = 0; i < 200; ++i) {
            streamer.update(camera);
            scheduler.update();
        }
    };
    settle(start);
    CollectedSet collected;
    const auto present = [&] {
        std::set<u64> ids;
        for (const auto& layer : streamer.layers())
            for (const auto& request : layer.requests) {
                const auto cell = scheduler.find(layer.handle, request.id);
                REQUIRE(cell);
                CHECK(streaming::Resident<ScatterCell>(cell).content->instances.size() * sizeof(Instance) <=
                      request.bytes);
                collected.forEachPresent(*cell.content, [&](const Instance& i) { ids.insert(i.id); });
            }
        return ids;
    };
    const std::set<u64> before = present();
    REQUIRE(before.size() > 100);
    const u64 taken = *before.begin();
    CHECK(collected.collect(taken));
    CHECK_FALSE(collected.collect(taken));

    settle(glm::normalize(up + dvec3(0.02, 0, 0)) * (1.5e6 + 12.0)); // 30 km away
    CHECK_FALSE(present().contains(taken));
    CHECK(scheduler.stats().residentBytes > 0);
    settle(start);
    std::set<u64> expected = before;
    expected.erase(taken);
    CHECK(present() == expected);

    settle(up * (1.5e6 + 1.0e5)); // high above: nothing is wanted
    for (const auto& layer : streamer.layers()) CHECK(layer.requests.empty());
}

TEST_CASE("scatter: selection keeps the largest on screen, within the cap, at a level that fits the distance") {
    ScatterCell cell;
    cell.origin = dvec3(0, 1000, 0);
    for (u32 i = 0; i < 4; ++i)
        cell.instances.push_back({100 + i, vec3(0, 0, -10.0f * static_cast<f32>(1u << (2 * i))), {1, 0, 0, 0}, 1.0f, 0});
    cell.instances.push_back({200, vec3(0, 0, -5), {1, 0, 0, 0}, 1.0f, 1}); // a kind without models
    const std::vector<KindShapes> kinds{{1.0, {{1.0, {0.0, 0.05, 0.5}, {2, 1, 1}, {1000, 100, 10}}}}, {}};
    const std::array<const ScatterCell*, 1> cells{&cell};
    CollectedSet collected;
    std::vector<Visible> out;
    // 1000 pixels per radian: the objects at 10, 40, 160 and 640 m are 100, 25, 6 and 1.6 pixels.
    selectVisible(cells, collected, kinds, cell.origin, 1000.0, {}, out);
    REQUIRE(out.size() == 3);
    CHECK(out[0].lod == 0);
    CHECK(out[1].lod == 1);
    CHECK(out[2].lod == 1);
    selectVisible(cells, collected, kinds, cell.origin, 1000.0, {.maxParts = 3}, out);
    CHECK(out.size() == 2); // two parts for the finest level, one for the next
    // Over the triangle budget, the nearest keeps its detail and the rest drop to the coarsest level.
    selectVisible(cells, collected, kinds, cell.origin, 1000.0, {.maxTriangles = 1100, .nearMetres = 0}, out);
    REQUIRE(out.size() == 3);
    CHECK(out[0].lod == 0);
    CHECK(out[1].lod == 2);
    CHECK(out[2].lod == 2);
    // Something small and near comes before something larger on screen that is farther away.
    ScatterCell mixed;
    mixed.origin = cell.origin;
    mixed.instances.push_back({1, vec3(0, 0, -200), {1, 0, 0, 0}, 40.0f, 0}); // 200 pixels
    mixed.instances.push_back({2, vec3(0, 0, -50), {1, 0, 0, 0}, 1.0f, 0});   // 20 pixels
    const std::array<const ScatterCell*, 1> both{&mixed};
    selectVisible(both, collected, kinds, mixed.origin, 1000.0, {.maxParts = 2}, out);
    REQUIRE(out.size() == 1);
    CHECK(out[0].scale == 1.0f);
    collected.collect(100);
    selectVisible(cells, collected, kinds, cell.origin, 1000.0, {}, out);
    CHECK(out.size() == 2);
}

TEST_CASE("scatter: nothing stands in a river or lake") {
    Plain forest(planet::Biome::TemperateForest);
    forest.height = 50.0; // well above sea level
    const Placer placer(forest, shipped());
    CHECK_FALSE(placer.build(middle(11), Range::Far, true, 1.0f, {})->instances.empty());
    forest.water = 52.0;
    CHECK(placer.build(middle(15), Range::Near, false, 1.0f, {})->instances.empty());
    CHECK(placer.build(middle(13), Range::Middle, true, 1.0f, {})->instances.empty());
    CHECK(placer.build(middle(11), Range::Far, true, 1.0f, {})->instances.empty());
}
