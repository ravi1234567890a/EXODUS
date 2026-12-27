#include "flight/ship.h"
#include "flight/station.h"

#include <doctest.h>

#include <cmath>

using namespace exo;
using namespace exo::flight;

namespace {

constexpr f64 kStep = 1.0 / 60.0;

class Smooth final : public PlanetSurface {
public:
    Smooth() {
        m_desc.radius = 1.5e6;
        m_desc.maxElevation = 8000;
        m_desc.minElevation = -8000;
        m_desc.atmosphereHeight = 60e3;
    }
    const PlanetDesc& desc() const override { return m_desc; }
    f64 elevation(const dvec3&, f64) const override { return 0.0; }
    SurfaceSample sample(const dvec3&, f64) const override { return {}; }

private:
    PlanetDesc m_desc;
};

// A ship `below` metres under the berth, nose straight up at it.
struct Approach {
    Smooth surface;
    FrameTree tree;
    PlanetFrames frames = PlanetFrames::create(tree, {}, surface.desc());
    Ship ship{surface, tree, frames};
    StationSite station = stationAbove(surface.desc(), dvec3(1, 0, 0));
    f64 time = 0;

    explicit Approach(f64 below) {
        ship.upgrades.engineCore = true;
        ship.setPilot(true);
        const dvec3 up = glm::normalize(station.berth);
        const TangentFrame t = tangentFrame(up);
        ShipState s;
        s.position = station.berth - up * below;
        s.orientation = glm::quat_cast(glm::dmat3(t.east, glm::cross(-up, t.east), -up)); // -Z is up
        ship.restore(s);
    }
    void run(f64 seconds, f64 throttle) {
        ShipControls c;
        c.throttle = throttle;
        for (int i = 0; i < static_cast<int>(seconds / kStep); ++i) {
            frames.setTime(tree, surface.desc(), time += kStep);
            ship.step(c, kStep);
        }
    }
    f64 distance() const { return glm::distance(ship.surfaceState().position, station.berth); }
    f64 speed() const { return glm::length(ship.surfaceState().velocity); }
};

} // namespace

TEST_CASE("station: it hangs level above the air, with the berth underneath") {
    const Smooth surface;
    const StationSite s = stationAbove(surface.desc(), dvec3(0.6, 0.0, 0.8));
    const dvec3 up = glm::normalize(s.position);
    CHECK(glm::length(s.position) == doctest::Approx(surface.desc().radius + kStationAltitude));
    CHECK(glm::dot(s.orientation * dvec3(0, 1, 0), up) == doctest::Approx(1.0));
    CHECK(glm::length(s.berth) == doctest::Approx(glm::length(s.position) + kStationBerth.y));
    CHECK(canDock(s, s.berth, 0.0));
    CHECK_FALSE(canDock(s, s.berth, kDockSpeed + 1.0));
    CHECK_FALSE(canDock(s, s.berth - up * (kDockRange + 1.0), 0.0));
}

TEST_CASE("station: a ship left alone beside it stays beside it") {
    Approach a(100.0);
    a.run(30.0, 0.0);
    CHECK(a.distance() < 110.0);
}

TEST_CASE("station: full throttle at the berth slows the ship enough to dock") {
    Approach a(8000.0);
    a.ship.setStation(a.station, true);
    for (int i = 0; i < 1200 && !canDock(a.station, a.ship.surfaceState().position, a.speed()); ++i) a.run(0.1, 1.0);
    CHECK(canDock(a.station, a.ship.surfaceState().position, a.speed()));
    CHECK(a.time < 90.0);

    Approach free(8000.0); // with no berth to heed it goes straight past
    free.run(a.time, 1.0);
    CHECK(free.speed() > 500.0);
}

TEST_CASE("station: flying away from the berth is not held back") {
    Approach a(100.0);
    a.ship.setStation(a.station, true);
    a.run(10.0, -0.25);
    CHECK(a.speed() > 60.0);
}

TEST_CASE("station: the clamps ease the ship into the berth") {
    const Smooth surface;
    const StationSite s = stationAbove(surface.desc(), dvec3(1, 0, 0));
    KinematicState from;
    from.position = s.berth + dvec3(0.0, 100.0, 0.0);
    from.velocity = dvec3(20.0, 0.0, 0.0);
    CHECK(glm::distance(dockingPose(s, from, 0.0).position, from.position) < 1e-6);
    const KinematicState end = dockingPose(s, from, kDockSeconds);
    CHECK(glm::distance(end.position, s.berth) < 1e-6);
    CHECK(glm::length(end.velocity) == 0.0);
}

TEST_CASE("station: the ship cannot fly through it, however fast") {
    Approach a(100.0);
    // A plate 4 m thick across the middle of the station, well above the berth.
    const physics::Collider plate = physics::Collider::fromBoxes({{dvec3(0.0), dvec3(30.0, 2.0, 30.0), {1, 0, 0, 0}}});
    StationSite site = a.station;
    site.solid = &plate;
    const dvec3 up = glm::normalize(site.position);
    KinematicState ship;
    ship.orientation = a.ship.surfaceState().orientation;
    ship.velocity = up * 2000.0;
    ship.position = site.position + up * 60.0; // a step that would carry it clean past
    const f64 into = collide(site, site.position - up * 60.0, ship);
    CHECK(into == doctest::Approx(2000.0));
    CHECK(glm::dot(ship.position - site.position, up) < -2.0);
    CHECK(glm::dot(ship.velocity, up) == doctest::Approx(0.0).epsilon(1e-6));

    KinematicState clear = ship;
    clear.position = site.berth;
    clear.velocity = up * 5.0;
    CHECK(collide(site, site.berth, clear) == 0.0);
    CHECK(glm::distance(clear.position, site.berth) < 1e-9);
}

TEST_CASE("station: flying into it stops the ship and damages it") {
    Approach a(300.0);
    const physics::Collider plate = physics::Collider::fromBoxes({{dvec3(0.0), dvec3(60.0, 5.0, 60.0), {1, 0, 0, 0}}});
    StationSite site = a.station;
    site.solid = &plate;
    a.ship.setStation(site, false);
    a.run(15.0, 1.0);
    const dvec3 up = glm::normalize(site.position);
    CHECK(glm::dot(a.ship.surfaceState().position - site.position, up) < 0.0);
    CHECK(a.ship.hull() < 1.0);
}

TEST_CASE("station: the clamps do not reach a ship above it") {
    const Smooth surface;
    const StationSite s = stationAbove(surface.desc(), dvec3(1, 0, 0));
    CHECK_FALSE(canDock(s, s.berth + glm::normalize(s.berth) * 60.0, 0.0));
}

TEST_CASE("ships: a faster one flies faster, a tougher one takes less harm") {
    const auto speedAfter = [](f64 speed) {
        Approach a(100.0);
        a.ship.tune.speed = speed;
        a.ship.placeAbove(dvec3(1, 0, 0), 100e3); // level, well above the air
        a.run(150.0, 0.2);
        return a.speed();
    };
    CHECK(speedAfter(1.3) == doctest::Approx(1.3 * speedAfter(1.0)).epsilon(0.1));

    const physics::Collider plate = physics::Collider::fromBoxes({{dvec3(0.0), dvec3(60.0, 5.0, 60.0), {1, 0, 0, 0}}});
    const auto crash = [&](f64 armour) {
        Approach a(150.0);
        a.ship.tune.armour = armour;
        StationSite site = a.station;
        site.solid = &plate;
        a.ship.setStation(site, false);
        a.run(20.0, 0.004); // about 20 m/s into the plate
        return a.ship.hull();
    };
    CHECK(crash(1.0) < 1.0);
    CHECK(crash(1.6) > crash(1.0));
}
