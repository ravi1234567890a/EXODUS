#include "flight/bike.h"
#include "flight/camera.h"
#include "flight/controls.h"
#include "flight/ship.h"
#include "flight/ship_shape.h"
#include "flight/walker.h"
#include "physics/environment.h"

#include <doctest.h>

#include <algorithm>
#include <cmath>

using namespace exo;
using namespace exo::flight;

namespace {

constexpr f64 kStep = 1.0 / 60.0;

// A smooth ball, optionally tilted around +X so that the ground there is a slope.
class Ball final : public PlanetSurface {
public:
    // `from`: metres along +z where a slope begins, flat before it; negative for a slope everywhere.
    explicit Ball(f64 slope = 0.0, bool ocean = false, f64 from = -1.0, bool airless = false)
        : m_slope(slope), m_from(from) {
        m_desc.radius = 1.5e6;
        m_desc.maxElevation = 8000;
        m_desc.minElevation = -8000;
        m_desc.atmosphereHeight = airless ? 0.0 : 60e3;
        m_desc.hasOcean = ocean;
    }
    const PlanetDesc& desc() const override { return m_desc; }
    f64 elevation(const dvec3& d, f64) const override {
        const f64 along = m_from < 0.0 ? d.z * m_desc.radius : std::max(0.0, d.z * m_desc.radius - m_from);
        return std::clamp(m_slope * along, -2000.0, 2000.0) + (m_desc.hasOcean ? -100.0 : 0.0);
    }
    SurfaceSample sample(const dvec3& d, f64 w) const override {
        SurfaceSample s;
        s.elevation = elevation(d, w);
        if (m_from < 0.0 || d.z * m_desc.radius > m_from) s.slope = (dvec3(0, 0, 1) - d * d.z) * m_slope;
        return s;
    }

private:
    PlanetDesc m_desc;
    f64 m_slope, m_from;
};

struct World {
    explicit World(f64 slope = 0.0, bool ocean = false, f64 from = -1.0, bool airless = false)
        : surface(slope, ocean, from, airless), planet(PlanetFrames::create(tree, {}, surface.desc())), ship(surface, tree, planet) {
        ship.placeAbove(dvec3(1, 0, 0), 0.0);
    }
    Ball surface;
    FrameTree tree;
    PlanetFrames planet;
    Ship ship;
    std::vector<ShipEvent> events;
    f64 time = 0;

    void run(f64 seconds, const ShipControls& c = {}) {
        for (int i = 0; i < static_cast<int>(seconds / kStep); ++i) {
            planet.setTime(tree, surface.desc(), time += kStep);
            ship.step(c, kStep);
            for (const auto& e : ship.takeEvents()) events.push_back(e);
        }
    }
    int count(ShipEventType t) const {
        return static_cast<int>(std::count_if(events.begin(), events.end(), [&](const auto& e) { return e.type == t; }));
    }
    f64 tilt() const {
        const KinematicState s = ship.surfaceState();
        return std::acos(std::clamp(glm::dot(s.orientation * dvec3(0, 1, 0), glm::normalize(s.position)), -1.0, 1.0));
    }
};

ShipControls lift(f64 v) {
    ShipControls c;
    c.lift = v;
    return c;
}

} // namespace

TEST_CASE("flight: gravity falls with the square of distance and the air ends at the top") {
    Ball ball;
    const PlanetDesc& p = ball.desc();
    CHECK(glm::length(physics::gravity(p, dvec3(p.radius, 0, 0))) == doctest::Approx(9.81));
    CHECK(glm::length(physics::gravity(p, dvec3(0, 2 * p.radius, 0))) == doctest::Approx(9.81 / 4));
    CHECK(physics::airDensity(p, 0) == doctest::Approx(1.225));
    CHECK(physics::airDensity(p, 30e3) < 0.03);
    CHECK(physics::airDensity(p, p.atmosphereHeight - 1) < 1e-6);
    CHECK(physics::airDensity(p, p.atmosphereHeight) == 0.0);
}

TEST_CASE("flight: a parked ship stays exactly where it is while the planet turns") {
    World w;
    const dvec3 start = w.ship.surfaceState().position;
    w.run(120);
    CHECK(w.ship.landed());
    CHECK(glm::length(w.ship.surfaceState().position - start) == 0.0);
    const KinematicState inertial = w.tree.convert(w.ship.body(), w.planet.inertial);
    CHECK(glm::length(inertial.velocity) == doctest::Approx(6.283185307179586 / 86400 * glm::length(start)));
}

TEST_CASE("flight: a short drop settles on the gear without harm") {
    World w;
    w.ship.placeAbove(dvec3(1, 0, 0), 0.6);
    w.ship.setPilot(false); // nobody holding the height
    w.run(6);
    CHECK(w.ship.landed());
    CHECK(w.ship.hull() == 1.0);
    CHECK(w.count(ShipEventType::Landed) == 1);
    CHECK(std::abs(w.ship.telemetry().groundClearance) < 0.3);
    CHECK(w.tilt() < 0.03);
}

TEST_CASE("flight: the gear holds the ship still on a slope") {
    World w(0.12); // about 7 degrees
    w.ship.placeAbove(dvec3(1, 0, 0), 0.5);
    w.run(8, lift(-1));
    const dvec3 settled = w.ship.surfaceState().position;
    CHECK(w.ship.landed());
    ShipState s = w.ship.state();
    s.landed = false; // awake: only friction holds it now
    w.ship.restore(s);
    w.run(5);
    CHECK(glm::length(w.ship.surfaceState().position - settled) < 0.3);
    CHECK(w.ship.hull() == 1.0);
}

TEST_CASE("flight: take off, hover and land again") {
    World w;
    w.run(3, lift(1));
    CHECK(w.count(ShipEventType::TookOff) == 1);
    CHECK(w.ship.telemetry().groundClearance > 8);
    w.run(8);
    CHECK(std::abs(w.ship.telemetry().verticalSpeed) < 0.2); // assistance holds the height
    w.run(60, lift(-1));
    CHECK(w.ship.landed());
    CHECK(w.ship.hull() == 1.0);
    CHECK(w.count(ShipEventType::HardImpact) == 0);
}

TEST_CASE("flight: without the engine core the ship only hops") {
    World w;
    w.run(150, lift(1));
    CHECK(w.ship.telemetry().groundClearance < Ship::kHopCeiling + 300);
    CHECK(w.ship.telemetry().groundClearance > Ship::kHopCeiling - 300);
    ShipControls go;
    go.throttle = 1;
    go.boost = true;
    w.run(60, go);
    CHECK(w.ship.telemetry().speed < Ship::kHopSpeed + 20);
    CHECK(w.ship.telemetry().altitude < 10e3);
    CHECK(w.count(ShipEventType::ReachedOrbit) == 0);
}

TEST_CASE("flight: with the engine core the ship reaches orbit and comes back down in one piece") {
    World w;
    w.ship.upgrades.engineCore = true;
    w.run(2, lift(1));
    f64 jump = 0;
    dvec3 last = w.ship.surfaceState().position;
    for (int i = 0; i < 600 && w.ship.telemetry().altitude < 75e3; ++i) {
        w.run(1, lift(1));
        const dvec3 now = w.ship.surfaceState().position;
        jump = std::max(jump, glm::length(now - last));
        last = now;
    }
    CHECK(w.count(ShipEventType::ReachedOrbit) == 1);
    CHECK(w.ship.body().frame == w.planet.inertial);
    CHECK(jump < 1000); // no teleport where the simulation changes frames (the climb itself is up to 900 m/s)
    for (int i = 0; i < 900 && !w.ship.landed(); ++i) w.run(1, lift(-1));
    CHECK(w.count(ShipEventType::EnteredAtmosphere) == 1);
    CHECK(w.ship.body().frame == w.planet.surface);
    CHECK(w.ship.landed());
    CHECK(w.ship.hull() == 1.0);
}

TEST_CASE("flight: dropping with assistance off damages the ship") {
    World w;
    w.ship.placeAbove(dvec3(1, 0, 0), 12.0);
    w.ship.setAssist(false);
    w.run(6);
    CHECK(w.ship.hull() < 1.0);
    CHECK(w.ship.hull() > 0.0);
    CHECK(w.count(ShipEventType::HardImpact) > 0);

    World high;
    high.ship.placeAbove(dvec3(1, 0, 0), 3000.0);
    high.ship.setAssist(false);
    high.run(60);
    CHECK(high.ship.destroyed());
    CHECK(high.count(ShipEventType::Destroyed) == 1);
    CHECK(glm::length(high.ship.surfaceState().position) > high.surface.desc().radius);
}

TEST_CASE("flight: a steep, fast entry heats the hull") {
    World w;
    ShipState s = w.ship.state();
    s.position = dvec3(w.surface.desc().radius + 30e3, 0, 0);
    s.velocity = dvec3(0, 0, -3500);
    s.landed = false;
    s.assist = false;
    w.ship.restore(s);
    w.run(8);
    CHECK(w.ship.telemetry().noseTemperature > 1400);
    CHECK(w.ship.hull() < 1.0);
    CHECK(w.ship.telemetry().speed < 3500);
}

TEST_CASE("flight: saving and restoring carries on identically") {
    World a, b;
    a.run(4, lift(1));
    b.run(4, lift(1));
    b.ship.restore(a.ship.state());
    ShipControls c;
    c.throttle = 0.5;
    a.run(5, c);
    b.run(5, c);
    CHECK(glm::length(a.ship.surfaceState().position - b.ship.surfaceState().position) < 0.01);
}

TEST_CASE("flight: a save that lost the gear flag still restores a landed ship onto its feet") {
    World w;
    ShipState s = w.ship.state();
    s.gearDown = false;
    w.ship.restore(s);
    CHECK(w.ship.gearDown());
}

TEST_CASE("flight: an overturned ship is not landed, and can be flown back upright") {
    World w;
    ShipState s = w.ship.state();
    s.orientation = glm::angleAxis(1.5707963267948966, s.orientation * dvec3(0, 0, -1)) * s.orientation;
    s.position += glm::normalize(s.position) * 3.0;
    s.landed = false;
    w.ship.restore(s);
    w.ship.setPilot(false);
    w.run(10);
    CHECK_FALSE(w.ship.landed());
    CHECK_FALSE(w.ship.canDisembark());
    CHECK(w.count(ShipEventType::Landed) == 0);
    w.ship.setPilot(true);
    w.run(8, lift(1));
    w.run(60, lift(-1));
    CHECK(w.ship.landed());
    CHECK(w.tilt() < 0.1);
}

TEST_CASE("flight: a wreck coming to rest is not a landing") {
    World w;
    w.ship.placeAbove(dvec3(1, 0, 0), 500.0);
    w.ship.setAssist(false);
    w.run(40);
    CHECK(w.ship.destroyed());
    CHECK(w.count(ShipEventType::Landed) == 0);
    CHECK_FALSE(w.ship.canDisembark());
}

TEST_CASE("flight: starting the engines is not taking off") {
    World w;
    ShipControls c;
    c.lift = 0.1; // awake, too little to matter before it is released
    w.run(0.05, c);
    w.run(3);
    CHECK(w.count(ShipEventType::TookOff) == 0);
    CHECK(w.count(ShipEventType::Landed) == 0);
}

TEST_CASE("flight: a landing reports how hard it touched down") {
    World w;
    w.ship.placeAbove(dvec3(1, 0, 0), 0.6);
    w.ship.setPilot(false);
    w.run(6);
    REQUIRE(w.count(ShipEventType::Landed) == 1);
    CHECK(w.events.back().speed == doctest::Approx(std::sqrt(2 * 9.81 * 0.6)).epsilon(0.15));
}

TEST_CASE("flight: the player steps out onto the ground beside the ship") {
    World w;
    CHECK(w.ship.canDisembark());
    const KinematicState exit = w.ship.exitPoint();
    CHECK(exit.frame == w.planet.surface);
    CHECK(glm::length(exit.position) == doctest::Approx(w.surface.desc().radius));
    CHECK(glm::length(exit.position - w.ship.hatchPosition()) < 6);
    CHECK(glm::dot(exit.orientation * dvec3(0, 1, 0), glm::normalize(exit.position)) == doctest::Approx(1.0));
    w.run(1, lift(1));
    CHECK_FALSE(w.ship.canDisembark());

    World sea(0.0, true);
    CHECK_FALSE(sea.ship.canDisembark()); // water is not somewhere to step out
}

TEST_CASE("flight: the chase camera stays behind the ship and above the ground") {
    World w;
    FlightCamera camera;
    const CameraPose pose = camera.update(w.ship.interpolated(1.0), w.surface, kStep);
    const KinematicState s = w.ship.surfaceState();
    CHECK(glm::dot(pose.position - s.position, s.orientation * dvec3(0, 0, 1)) > 15);
    for (int i = 0; i < 60; ++i) {
        const CameraPose low = camera.update(s, w.surface, kStep, {0.0, 0.1}); // look up, swinging the camera down
        REQUIRE(glm::length(low.position) >= w.surface.desc().radius + 1.49);
    }
}

TEST_CASE("flight: assisted flight at full throttle does not fly into rising ground") {
    for (const f64 slope : {0.2, 0.5, 1.0, 3.0})
        for (const bool boost : {false, true}) {
            CAPTURE(slope);
            CAPTURE(boost);
            World world(slope, false, 2500.0); // flat, then a long hillside 2000 m high
            // Nose along +z, where the hill is, a little above the ground.
            ShipState start;
            start.position = dvec3(world.surface.desc().radius + 20.0, 0, 0);
            start.orientation = glm::quat_cast(dmat3(dvec3(0, 1, 0), dvec3(1, 0, 0), dvec3(0, 0, -1)));
            world.ship.restore(start);
            f64 fastest = 0.0;
            for (int i = 0; i < 40 * 60; ++i) {
                ShipControls c;
                c.throttle = 1.0;
                c.boost = boost;
                c.lift = world.ship.telemetry().groundClearance < 150.0 ? 1.0 : 0.0;
                world.run(kStep, c);
                fastest = std::max(fastest, world.ship.telemetry().speed);
                REQUIRE_FALSE(world.ship.destroyed());
            }
            CHECK(world.ship.hull() == 1.0);
            CHECK(fastest > 100.0);                           // flat ground is still flown fast
            CHECK(world.ship.surfaceState().position.z > 2500.0); // and the hill is climbed, not stopped at
        }
}

TEST_CASE("flight: the throttle stays set and catches at zero") {
    Input input;
    FlightInput::bind(input, Config{});
    FlightInput flight;
    input.beginFrame();
    input.setKey(26, true); // W
    flight.update(input, 0.5);
    CHECK(flight.controls().throttle == doctest::Approx(0.3));
    input.setKey(26, false);
    flight.update(input, 1.0);
    CHECK(flight.controls().throttle == doctest::Approx(0.3));
    input.setKey(22, true); // S
    flight.update(input, 1.0);
    CHECK(flight.controls().throttle == 0.0);
}

TEST_CASE("flight: the stand-in hull faces outward and matches the feet") {
    const Shape up = makeShipShape(false), down = makeShipShape(true);
    CHECK(down.indices.size() > up.indices.size());
    f64 lowest = 0;
    for (const auto& v : down.vertices) lowest = std::min<f64>(lowest, v.position.y);
    CHECK(lowest == doctest::Approx(-Ship::kGearHeight));
}

TEST_CASE("flight: parking never fails, even where nothing is level") {
    World flat;
    parkNear(flat.ship, flat.surface, dvec3(1, 0, 0));
    CHECK(flat.ship.landed());

    World steep(1.5); // far steeper than the gear can hold
    parkNear(steep.ship, steep.surface, dvec3(1, 0, 0));
    steep.run(5.0);
    CHECK_FALSE(steep.ship.destroyed());
}

namespace {
void walk(Walker& walker, const WalkInput& input, f64 seconds, std::span<const Obstacle> obstacles = {}) {
    for (int i = 0; i < static_cast<int>(seconds / kStep); ++i) walker.step(input, obstacles, kStep);
}
f64 height(const Walker& walker, const PlanetSurface& surface) {
    return glm::length(walker.feet()) - surface.desc().radius - surface.elevation(glm::normalize(walker.feet()), 1.0);
}
} // namespace

TEST_CASE("walk: walks and runs along the ground, and comes down from a jump") {
    Ball ball;
    Walker walker(ball);
    walker.place(dvec3(ball.desc().radius, 0, 0), dvec3(0, 1, 0));
    const dvec3 start = walker.feet();
    walk(walker, {.forward = 1}, 5.0);
    CHECK(glm::distance(walker.feet(), start) == doctest::Approx(5.0 * Walker::kWalkSpeed).epsilon(0.05));
    CHECK(height(walker, ball) == doctest::Approx(0.0).epsilon(0.001));
    walk(walker, {}, 1.0);
    const dvec3 stopped = walker.feet();
    walk(walker, {}, 1.0);
    CHECK(glm::distance(walker.feet(), stopped) < 0.001);

    walker.step({.jump = true}, {}, kStep);
    f64 highest = 0;
    for (int i = 0; i < 120; ++i) {
        walker.step({}, {}, kStep);
        highest = std::max(highest, height(walker, ball));
    }
    CHECK(highest > 0.6);
    CHECK(highest < 1.5);
    CHECK(walker.grounded());
}

TEST_CASE("walk: climbs a gentle slope but not a cliff") {
    for (const f64 slope : {0.3, 2.0}) {
        CAPTURE(slope);
        Ball ball(slope);
        Walker walker(ball);
        walker.place(dvec3(ball.desc().radius, 0, 0), dvec3(0, 0, 1)); // uphill
        walk(walker, {.forward = 1}, 3.0);
        const f64 climbed = glm::length(walker.feet()) - ball.desc().radius;
        if (slope < 1.0)
            CHECK(climbed > 2.0);
        else
            CHECK(climbed < 0.5);
    }
}

TEST_CASE("walk: a rock stops the walker, who can stand on a low one") {
    Ball ball;
    Walker walker(ball);
    walker.place(dvec3(ball.desc().radius, 0, 0), dvec3(0, 1, 0));
    const f64 r = ball.desc().radius;
    const Obstacle tall{glm::normalize(dvec3(r, 5.0, 0)) * r, 1.0, 2.0};
    walk(walker, {.forward = 1}, 3.0, std::span(&tall, 1));
    CHECK(glm::distance(walker.feet(), tall.base) == doctest::Approx(1.0 + Walker::kRadius).epsilon(0.02));

    walker.place(dvec3(r, 0, 0), dvec3(0, 1, 0));
    const Obstacle step{glm::normalize(dvec3(r, 5.0, 0)) * r, 1.0, 0.3};
    walk(walker, {.forward = 1}, 5.0 / Walker::kWalkSpeed, std::span(&step, 1));
    CHECK(height(walker, ball) == doctest::Approx(0.3).epsilon(0.02));
}

TEST_CASE("walk: the sea is waded into but not walked under") {
    Ball ball(0.3, true); // the ground falls towards -Z, into water
    Walker walker(ball);
    const dvec3 shore = glm::normalize(dvec3(1, 0, 110.0 / (0.3 * ball.desc().radius)));
    walker.place(shore * ball.desc().radius, dvec3(0, 0, -1));
    walk(walker, {.forward = 1}, 20.0);
    const f64 depth = ball.desc().radius + ball.desc().seaLevel - glm::length(walker.feet());
    CHECK(depth <= Walker::kWadeDepth + 0.01);
    CHECK(depth > 0.5);
}

TEST_CASE("flight: assisted descent lands on a gentle slope and holds off a steep one, unharmed") {
    for (const f64 slope : {0.1, 0.25, 0.45, 0.7, 1.2})
        for (const f64 heading : {0.0, 1.5708, 3.14159, 4.7}) {
            CAPTURE(slope);
            CAPTURE(heading);
            World w(slope);
            w.ship.placeAbove(dvec3(1, 0, 0), 20.0, heading);
            ShipControls down;
            down.lift = -1;
            w.run(30.0, down);
            CHECK(w.ship.hull() > 0.95);
            CHECK(w.ship.landed() == (slope < Ship::kSteepestLanding));
            if (slope > Ship::kSteepestLanding) {
                CHECK(w.ship.telemetry().groundClearance > 1.0);
                CHECK(w.ship.telemetry().speed < 1.0);
            }
        }
}

TEST_CASE("walk: walls of a hull stop the walker, its doorway lets them in and its deck carries them") {
    Ball ball;
    Walker walker(ball);
    const f64 r = ball.desc().radius;
    // Model space is laid on the ground at (r, 0, 0): +Y out of the planet, -Z along the walker's way.
    const Hull place{nullptr, dvec3(r, 0, 0), glm::quat_cast(dmat3(dvec3(0, 0, -1), dvec3(1, 0, 0), dvec3(0, -1, 0)))};
    const auto box = [](dvec3 centre, dvec3 half) { return physics::Box{centre, half}; };
    // A wall 5 m ahead with a doorway 1.4 m wide, and beyond it a deck 0.3 m up under a far wall.
    const physics::Collider collider = physics::Collider::fromBoxes(
        {box({-2.7, 1.5, -5}, {2, 1.5, 0.1}), box({2.7, 1.5, -5}, {2, 1.5, 0.1}), box({0, 0.15, -9}, {3, 0.15, 3}),
         box({0, 1.5, -12}, {3, 1.5, 0.1})});
    const Hull hull{&collider, place.position, place.orientation};
    const auto go = [&](const dvec3& start, f64 seconds) {
        walker.place(start, dvec3(0, 1, 0));
        for (int i = 0; i < static_cast<int>(seconds / kStep); ++i)
            walker.step({.forward = 1}, {}, kStep, std::span(&hull, 1));
        return glm::conjugate(hull.orientation) * (walker.feet() - hull.position);
    };
    const dvec3 blocked = go(dvec3(r, 0, -2.0), 4.0);
    CHECK(blocked.z == doctest::Approx(-4.9 + Walker::kRadius).epsilon(0.02));
    const dvec3 inside = go(dvec3(r, 0, 0), 6.0);
    CHECK(inside.z == doctest::Approx(-11.9 + Walker::kRadius).epsilon(0.02));
    CHECK(height(walker, ball) == doctest::Approx(0.3).epsilon(0.05));
}

namespace {
void ride(Bike& bike, const BikeInput& input, f64 seconds, std::span<const Obstacle> obstacles = {}) {
    for (int i = 0; i < static_cast<int>(seconds / kStep); ++i) bike.step(input, obstacles, kStep);
}
f64 height(const Bike& bike, const PlanetSurface& surface) {
    return glm::length(bike.position()) - surface.desc().radius - surface.elevation(glm::normalize(bike.position()), 1.0);
}
} // namespace

TEST_CASE("bike: floats at its ride height, speeds up, brakes, turns and hops") {
    Ball ball;
    Bike bike(ball);
    bike.place(dvec3(ball.desc().radius, 0, 0), dvec3(0, 1, 0));
    ride(bike, {}, 3.0);
    CHECK(height(bike, ball) == doctest::Approx(Bike::kRideHeight).epsilon(0.02));
    CHECK(bike.speed() == doctest::Approx(0.0));
    ride(bike, {.throttle = 1}, 5.0);
    CHECK(bike.speed() == doctest::Approx(Bike::kSpeed).epsilon(0.01));
    CHECK(height(bike, ball) == doctest::Approx(Bike::kRideHeight).epsilon(0.1));
    ride(bike, {.throttle = -1}, 1.3);
    CHECK(std::abs(bike.speed()) < 6.0);
    ride(bike, {}, 3.0);
    CHECK(bike.speed() < 0.1);
    const dvec3 before = bike.facing();
    ride(bike, {.steer = 1}, 0.8);
    CHECK(glm::dot(bike.facing(), glm::cross(before, glm::normalize(bike.position()))) > 0.4); // turned right
    ride(bike, {}, 2.0);
    bike.step({.hop = true}, {}, kStep);
    f64 highest = 0.0;
    for (int i = 0; i < 180; ++i) {
        bike.step({}, {}, kStep);
        highest = std::max(highest, height(bike, ball));
    }
    CHECK(highest > 2.0);
    CHECK(height(bike, ball) == doctest::Approx(Bike::kRideHeight).epsilon(0.1));
}

TEST_CASE("bike: climbs a hill, and stops at a cliff, a rock and deep water") {
    for (const f64 slope : {0.4, 2.0}) {
        CAPTURE(slope);
        Ball ball(slope);
        Bike bike(ball);
        bike.place(dvec3(ball.desc().radius, 0, 0), dvec3(0, 0, 1));
        ride(bike, {.throttle = 1}, 3.0);
        const f64 climbed = glm::length(bike.position()) - ball.desc().radius - Bike::kRideHeight;
        if (slope < Bike::kSteepest) {
            CHECK(climbed > 10.0);
            CHECK(height(bike, ball) > 0.4);
        } else {
            CHECK(climbed < 3.0);
        }
    }
    Ball ball;
    Bike bike(ball);
    const f64 r = ball.desc().radius;
    bike.place(dvec3(r, 0, 0), dvec3(0, 1, 0));
    const Obstacle rock{glm::normalize(dvec3(r, 20.0, 0)) * r, 1.0, 2.0};
    ride(bike, {.throttle = 1}, 4.0, std::span(&rock, 1));
    CHECK(glm::distance(bike.position(), rock.base) < 3.0);
    CHECK(bike.speed() < 3.0);

    Ball sea(0.0, true); // 100 m of water
    Bike boat(sea);
    boat.place(dvec3(sea.desc().radius, 0, 0), dvec3(0, 1, 0));
    ride(boat, {.throttle = 1}, 2.0);
    CHECK(boat.speed() < 0.1);
}

TEST_CASE("flight: holding down from high over an airless world lands without harm") {
    World w(0.0, false, -1.0, true);
    w.ship.upgrades.engineCore = true;
    w.ship.setPilot(true);
    w.ship.placeAbove(dvec3(1, 0, 0), 10'000.0);
    w.run(150.0, lift(-1.0));
    CHECK(w.ship.hull() == 1.0);
    CHECK(w.ship.landed());
    CHECK(w.count(ShipEventType::Destroyed) == 0);
}

TEST_CASE("flight: holding up reaches open space in about two minutes") {
    World w;
    w.ship.upgrades.engineCore = true;
    w.ship.setPilot(true);
    f64 seconds = 0;
    const auto height = [&] { return glm::length(w.ship.surfaceState().position) - w.surface.desc().radius; };
    for (; height() < w.surface.desc().atmosphereHeight && seconds < 400; seconds += 5.0) w.run(5.0, lift(1.0));
    CHECK(seconds <= 140.0);
    CHECK(w.ship.hull() == 1.0);
}
