#include "ecs/registry.h"

#include <doctest.h>

#include <map>
#include <memory>

using namespace exo;

namespace {
struct Position {
    f32 x = 0;
};
struct Velocity {
    f32 x = 0;
};
} // namespace

TEST_CASE("ecs: components, stale entities and removal") {
    Registry r;
    const Entity a = r.create(), b = r.create();
    r.add<Position>(a, {1});
    r.add<Position>(b, {2});
    r.add<Velocity>(b, {3});
    CHECK(r.get<Position>(b).x == 2);
    CHECK_FALSE(r.has<Velocity>(a));
    r.destroy(a);
    CHECK_FALSE(r.alive(a));
    CHECK_FALSE(r.tryGet<Position>(a));
    const Entity c = r.create(); // reuses a's slot
    CHECK(c.index == a.index);
    CHECK_FALSE(r.has<Position>(c));
    CHECK(r.get<Position>(b).x == 2); // moved by swap-and-pop, still found
    r.remove<Velocity>(b);
    CHECK_FALSE(r.has<Velocity>(b));
    CHECK(r.entityCount() == 2);
}

TEST_CASE("ecs: each visits exactly the entities with every component") {
    Registry r;
    std::map<u32, f32> expected;
    for (u32 i = 0; i < 1000; ++i) {
        const Entity e = r.create();
        r.add<Position>(e, {static_cast<f32>(i)});
        if (i % 7 == 0) {
            r.add<Velocity>(e, {1});
            expected[e.index] = static_cast<f32>(i) + 1;
        }
    }
    r.each<Position, Velocity>([](Entity, Position& p, Velocity& v) { p.x += v.x; });
    std::map<u32, f32> seen;
    r.each<Velocity, Position>([&](Entity e, Velocity&, Position& p) { seen[e.index] = p.x; });
    CHECK(seen == expected);
}

TEST_CASE("ecs: components may own memory") {
    Registry r;
    auto shared = std::make_shared<int>(5);
    for (int i = 0; i < 100; ++i) r.add<std::shared_ptr<int>>(r.create(), shared);
    CHECK(shared.use_count() == 101);
    std::vector<Entity> all = r.owners<std::shared_ptr<int>>();
    for (Entity e : all) r.destroy(e);
    CHECK(shared.use_count() == 1);
}
