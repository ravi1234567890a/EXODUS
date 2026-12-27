// The flight model on the game's real planet, rather than a smooth ball.
#include "flight/camera.h"
#include "flight/ship.h"
#include "planet/earthlike.h"

#include <doctest.h>

using namespace exo;
using namespace exo::flight;

namespace {

// Dry lowland, found the same way every run.
dvec3 lowland(const PlanetSurface& surface) {
    Random random(Seed{7}.child("test spot"));
    for (int i = 0; i < 2000; ++i) {
        dvec3 d{0.0};
        d.x = random.range(-1, 1);
        d.y = random.range(-0.6, 0.6);
        d.z = random.range(-1, 1);
        d = glm::normalize(d);
        const f64 height = surface.elevation(d, 1000.0);
        if (height > 100.0 && height < 900.0) return parkingSpot(surface, d);
    }
    return dvec3(0, 0, 1);
}

} // namespace

TEST_CASE("flight: park, take off, fly and land on the Earth-like planet") {
    const planet::EarthlikeSurface surface(planet::EarthlikeRecipe{.seed = Seed{7}});
    FrameTree tree;
    const PlanetFrames frames = PlanetFrames::create(tree, {}, surface.desc());
    Ship ship(surface, tree, frames);

    const dvec3 spot = lowland(surface);
    REQUIRE(ship.park(spot));
    CHECK(ship.hull() == 1.0);
    CHECK(ship.canDisembark());
    CHECK(ship.takeEvents().empty());

    const auto run = [&](f64 seconds, const ShipControls& c) {
        for (int i = 0; i < static_cast<int>(seconds * 60); ++i) ship.step(c, 1.0 / 60.0);
    };
    ShipControls climb;
    climb.lift = 1;
    run(8, climb);
    CHECK(ship.telemetry().groundClearance > 40);
    ShipControls cruise;
    cruise.throttle = 0.5;
    run(6, cruise);
    CHECK(ship.telemetry().speed > 40);
    run(10, {}); // stop
    CHECK(ship.telemetry().speed < 2);
    const bool water = ship.telemetry().onWater;
    ShipControls down;
    down.lift = -1;
    for (int i = 0; i < 180 && !ship.landed(); ++i) run(1, down);
    CHECK_FALSE(water);
    CHECK(ship.hull() == 1.0);
    CHECK(ship.gearDown());
}

TEST_CASE("flight: opening the throttle from parked lifts off and follows the ground without hitting it") {
    const planet::EarthlikeSurface surface(planet::EarthlikeRecipe{.seed = Seed{7}});
    FrameTree tree;
    const PlanetFrames frames = PlanetFrames::create(tree, {}, surface.desc());
    Ship ship(surface, tree, frames);
    REQUIRE(ship.park(lowland(surface)));

    for (const f64 throttle : {0.2, 1.0}) {
        ShipControls c;
        c.throttle = throttle;
        f64 lowest = 1e9;
        for (int i = 0; i < 60 * 40; ++i) {
            ship.step(c, 1.0 / 60.0);
            if (i > 60 * 5) lowest = std::min(lowest, ship.telemetry().groundClearance);
        }
        CHECK(ship.telemetry().speed > 0.8 * throttle * 150);
        CHECK(lowest > 2.0);
        CHECK(ship.hull() == 1.0);
    }
}

TEST_CASE("flight: holding down at full throttle skims the ground instead of hitting it") {
    const planet::EarthlikeSurface surface(planet::EarthlikeRecipe{.seed = Seed{7}});
    FrameTree tree;
    const PlanetFrames frames = PlanetFrames::create(tree, {}, surface.desc());
    Ship ship(surface, tree, frames);
    REQUIRE(ship.park(lowland(surface)));

    ShipControls c;
    c.throttle = 1;
    for (int i = 0; i < 60 * 20; ++i) ship.step(c, 1.0 / 60.0);
    c.lift = -1;
    for (int i = 0; i < 60 * 40; ++i) ship.step(c, 1.0 / 60.0);
    CHECK(ship.hull() == 1.0);
    // Closing the throttle turns the same input into a landing.
    c.throttle = 0;
    for (int i = 0; i < 60 * 120 && !ship.landed(); ++i) ship.step(c, 1.0 / 60.0);
    CHECK(ship.hull() == 1.0);
    CHECK((ship.landed() || ship.telemetry().onWater));
}
