#include "universe/system.h"
#include "universe/travel.h"

#include <vector>
#include <doctest.h>

#include <cmath>

using namespace exo;
using namespace exo::universe;

namespace {
PlanetDesc homeDesc() {
    PlanetDesc d;
    d.seed = {7};
    d.radius = 1500e3;
    d.maxElevation = 12e3;
    d.minElevation = -8e3;
    d.hasOcean = true;
    d.atmosphereHeight = 60e3;
    return d;
}
} // namespace

TEST_CASE("universe: sinCos matches the C library") {
    for (f64 a = -20.0; a <= 20.0; a += 0.0137) {
        f64 s = 0.0, c = 0.0;
        sinCos(a, s, c);
        CHECK(std::abs(s - std::sin(a)) < 2e-15);
        CHECK(std::abs(c - std::cos(a)) < 2e-15);
    }
}

TEST_CASE("universe: an orbit closes, obeys Kepler and has the velocity of its motion") {
    const f64 mu = 7.75e18;
    Orbit o{1.5e10, 0.3, 0.4, 1.1, 2.2, 0.7, 0.0};
    o.period = orbitalPeriod(o.semiMajorAxis, mu);

    const dvec3 start = orbitState(o, 0.0).position;
    CHECK(glm::length(orbitState(o, o.period).position - start) < 1e-3);
    CHECK(glm::length(orbitState(o, 1000.0 * o.period).position - start) < 1.0);

    for (int i = 0; i < 20; ++i) {
        const f64 t = o.period * i / 20.0;
        const OrbitState s = orbitState(o, t);
        const f64 r = glm::length(s.position);
        CHECK(r >= o.semiMajorAxis * (1.0 - o.eccentricity) * (1.0 - 1e-12));
        CHECK(r <= o.semiMajorAxis * (1.0 + o.eccentricity) * (1.0 + 1e-12));
        // Vis-viva: speed follows from distance.
        const f64 v2 = mu * (2.0 / r - 1.0 / o.semiMajorAxis);
        CHECK(glm::dot(s.velocity, s.velocity) == doctest::Approx(v2).epsilon(1e-10));
        const dvec3 moved = (orbitState(o, t + 0.5).position - orbitState(o, t - 0.5).position);
        CHECK(glm::length(moved - s.velocity) < 1e-3);
    }
}

TEST_CASE("universe: an orbit with no inclination runs counterclockwise seen from +Y") {
    const Orbit o{1.0e9, 0.0, 0.0, 0.0, 0.0, 0.0, 1000.0};
    const OrbitState s = orbitState(o, 0.0);
    CHECK(glm::cross(s.position, s.velocity).y > 0.0);
}

TEST_CASE("universe: systems are built around the home planet and keep their bodies apart") {
    for (u64 seed = 0; seed < 200; ++seed) {
        CAPTURE(seed);
        const StarSystem sys = generateSystem({seed}, homeDesc());
        REQUIRE(sys.home < sys.bodies.size());
        const Body& home = sys.bodies[sys.home];
        CHECK(home.kind == BodyKind::Home);
        CHECK(home.desc.radius == 1500e3);
        CHECK(home.desc.seed == Seed{7});
        // There is always a moon at home and a solid planet next out.
        REQUIRE(sys.home + 1 < sys.bodies.size());
        CHECK(sys.bodies[sys.home + 1].parent == static_cast<i32>(sys.home));

        f64 lastPlanetReach = sys.star.radius;
        bool nextOutIsSolid = false;
        for (std::size_t i = 0; i < sys.bodies.size(); ++i) {
            const Body& b = sys.bodies[i];
            const f64 nearest = b.orbit.semiMajorAxis * (1.0 - b.orbit.eccentricity);
            const f64 farthest = b.orbit.semiMajorAxis * (1.0 + b.orbit.eccentricity);
            CHECK(b.orbit.period > 0.0);
            CHECK(b.landable == (b.kind != BodyKind::GasGiant));
            if (b.parent < 0) {
                CHECK(nearest > lastPlanetReach);
                lastPlanetReach = farthest;
                if (i > sys.home && b.kind == BodyKind::Barren) nextOutIsSolid = true;
            } else {
                const Body& planet = sys.bodies[static_cast<std::size_t>(b.parent)];
                CHECK(planet.parent < 0);
                CHECK(nearest > 2.0 * planet.desc.radius + b.desc.radius);
            }
        }
        CHECK(nextOutIsSolid);
    }
}

TEST_CASE("universe: the same seed gives the same system, another seed a different one") {
    const StarSystem a = generateSystem({42}, homeDesc()), b = generateSystem({42}, homeDesc()),
                     c = generateSystem({43}, homeDesc());
    REQUIRE(a.bodies.size() == b.bodies.size());
    CHECK(a.star.name == b.star.name);
    for (std::size_t i = 0; i < a.bodies.size(); ++i) {
        const auto at = static_cast<u32>(i);
        CHECK(a.state(at, 12345.0).position == b.state(at, 12345.0).position);
    }
    CHECK(a.star.temperature != c.star.temperature);
}

TEST_CASE("universe: frame motions put every body where the orbits say") {
    const StarSystem sys = generateSystem({7}, homeDesc());
    const f64 t = 3.0e5;
    FrameTree tree;
    const FrameId star = tree.create({});
    std::vector<FrameId> frames;
    for (std::size_t i = 0; i < sys.bodies.size(); ++i) {
        const i32 parent = sys.bodies[i].parent;
        const FrameId under = parent < 0 ? star : frames[static_cast<std::size_t>(parent)];
        frames.push_back(tree.create(under, sys.frameMotion(static_cast<u32>(i), t)));
    }
    for (std::size_t i = 0; i < sys.bodies.size(); ++i) {
        const OrbitState expected = sys.state(static_cast<u32>(i), t);
        const KinematicState got = tree.convert(KinematicState{.frame = frames[i]}, star);
        CHECK(glm::length(got.position - expected.position) < 1e-3);
        CHECK(glm::length(got.velocity - expected.velocity) < 1e-6);
    }
}

TEST_CASE("universe: the sun direction agrees with the frames and goes round once a day") {
    const StarSystem sys = generateSystem({7}, homeDesc());
    const Body& home = sys.bodies[sys.home];
    for (f64 t : {0.0, 21600.0, 50000.0, 3.0e6}) {
        FrameTree tree;
        const FrameId star = tree.create({});
        const FrameId inertial = tree.create(star, sys.frameMotion(sys.home, t));
        f64 s = 0.0, c = 0.0;
        sinCos(0.5 * kTwoPi * std::fmod(t, home.desc.rotationPeriod) / home.desc.rotationPeriod, s, c);
        FrameMotion spin;
        spin.orientation = dquat(c, 0.0, s, 0.0);
        const FrameId surface = tree.create(inertial, spin);
        const dvec3 toStar = glm::normalize(-sys.state(sys.home, t).position);
        CHECK(glm::length(tree.convertDirection(star, toStar, surface) - sys.sunDirection(sys.home, t)) < 1e-12);
        CHECK(sys.sunlight(sys.home, t) == doctest::Approx(1.0).epsilon(0.12));
    }
    // Half a day turns the sky half round about the axis; the year moves the sun only a little in that time.
    const dvec3 morning = sys.sunDirection(sys.home, 0.0);
    const dvec3 evening = sys.sunDirection(sys.home, 0.5 * home.desc.rotationPeriod);
    CHECK(glm::length(dvec3(evening.x + morning.x, evening.y - morning.y, evening.z + morning.z)) <
          1.2 * kTwoPi * 0.5 * home.desc.rotationPeriod / home.orbit.period);
}

TEST_CASE("universe: seed 7 gives the same bits with every compiler") {
    const StarSystem sys = generateSystem({7}, homeDesc());
    CHECK(sys.star.name == "Mordoir");
    REQUIRE(sys.bodies.size() == 13);
    CHECK(sys.home == 2);
    CHECK(sys.star.temperature == 0x1.3829be52bcd8dp+12);
    CHECK(sys.star.radius == 0x1.cb7d0307153ffp+25);
    CHECK(sys.star.mu == 0x1.41ffab49cbe76p+62);
    CHECK(sys.state(0, 1.0e6).position == dvec3(-0x1.46f35040c815p+31, 0x1.5a3891d99dc63p+26, -0x1.e88ddb14cb726p+30));
    CHECK(sys.state(12, 1.0e6).position ==
          dvec3(0x1.814a473edf7f4p+35, -0x1.cd34d1c5e54efp+29, -0x1.40a6d1059525ep+34));
    CHECK(sys.sunDirection(sys.home, 1.0e6) ==
          dvec3(-0x1.c0a77815951bdp-1, 0x1.5d9bf7dd83d55p-7, -0x1.ed3fb00f0ae96p-2));
}

TEST_CASE("universe: the moon seen from home is its orbit, turned with the ground") {
    const StarSystem sys = generateSystem({7}, homeDesc());
    const u32 moon = sys.home + 1;
    for (f64 t : {0.0, 4.0e4, 2.0e6}) {
        const dvec3 seen = sys.seenFrom(sys.home, moon, t);
        CHECK(glm::length(seen) == doctest::Approx(glm::length(orbitState(sys.bodies[moon].orbit, t).position)));
        // The same turning that puts the sun in the sky: the angle between sun and moon survives it.
        const dvec3 toMoon = glm::normalize(sys.state(moon, t).position - sys.state(sys.home, t).position);
        const dvec3 toSun = glm::normalize(-sys.state(sys.home, t).position);
        CHECK(glm::dot(glm::normalize(seen), sys.sunDirection(sys.home, t)) ==
              doctest::Approx(glm::dot(toMoon, toSun)));
    }
}

TEST_CASE("universe: the game can start on a mid-morning") {
    for (u64 seed = 0; seed < 20; ++seed) {
        CAPTURE(seed);
        const StarSystem sys = generateSystem({seed}, homeDesc());
        for (const dvec3 up : {dvec3(1, 0, 0), glm::normalize(dvec3(0.3, 0.55, -0.7))}) {
            const f64 t = morningTime(sys, sys.home, up, 0.42);
            const f64 height = std::asin(glm::dot(sys.sunDirection(sys.home, t), up));
            CHECK(height > 0.38);
            CHECK(height < 0.45);
            CHECK(glm::dot(sys.sunDirection(sys.home, t + 600.0), up) > glm::dot(sys.sunDirection(sys.home, t), up));
        }
    }
}

TEST_CASE("universe: a surface frame turns there and back") {
    const StarSystem sys = generateSystem({7}, homeDesc());
    const dvec3 v(1.0, -2.0, 3.0);
    for (u32 i = 0; i < sys.bodies.size(); ++i)
        CHECK(glm::length(sys.fromSurface(i, sys.toSurface(i, v, 5.0e4), 5.0e4) - v) < 1e-12);
}

TEST_CASE("universe: there is nearly always an ice moon with thin air, circling the first gas giant") {
    int found = 0;
    for (u64 seed = 0; seed < 40; ++seed) {
        CAPTURE(seed);
        const StarSystem sys = generateSystem({seed}, homeDesc());
        if (!sys.iceMoon) continue;
        ++found;
        const Body& moon = sys.bodies[*sys.iceMoon];
        CHECK(moon.kind == BodyKind::Moon);
        CHECK(moon.landable);
        CHECK(moon.desc.atmosphereHeight > 0.0);
        CHECK(sys.bodies[sys.planetOf(*sys.iceMoon)].kind == BodyKind::GasGiant);
    }
    CHECK(found >= 36);
    CHECK(generateSystem({7}, homeDesc()).iceMoon.has_value()); // the game's own system
}

TEST_CASE("universe: the drive goes to the moon, another planet and back without flying through anything") {
    for (u64 seed = 0; seed < 12; ++seed) {
        const StarSystem sys = generateSystem({seed}, homeDesc());
        const u32 moon = sys.home + 1;
        u32 next = moon;
        while (sys.bodies[next].parent >= 0) ++next;
        std::vector<std::pair<u32, u32>> routes = {{sys.home, moon}, {sys.home, next}, {moon, sys.home}};
        if (const auto ice = sys.iceMoon)
            routes.insert(routes.end(), {{sys.home, *ice}, {*ice, sys.home}, {next, *ice}, {*ice, next}});
        for (const auto& [from, to] : routes) {
            // Every side of the body, including the one facing away from the target.
            for (const dvec3 side :
                 {dvec3(1, 0, 0), dvec3(-1, 0, 0), dvec3(0, 0, 1), dvec3(0, 0, -1), dvec3(0, 1, 0)}) {
                CAPTURE(seed);
                CAPTURE(from);
                CAPTURE(to);
                const f64 radius = sys.bodies[from].desc.radius;
                TravelDrive drive(sys);
                f64 clock = 1000.0;
                drive.start(from, to, side * (radius + 100e3), clock);
                f64 played = 0.0, lowest = 1e30;
                while (!drive.state().arrived && played < 180.0) {
                    drive.step(1.0 / 60.0, clock);
                    played += 1.0 / 60.0;
                    clock += 36.0 / 60.0; // the game's clock: a day in 40 minutes
                    const u32 near = drive.state().reference;
                    lowest = std::min(lowest, glm::length(drive.state().offset) - sys.bodies[near].desc.radius);
                    // Nor through the planet that either end circles.
                    const dvec3 ship = sys.state(near, clock).position + drive.state().offset;
                    for (const u32 body : {sys.planetOf(from), sys.planetOf(to)})
                        lowest = std::min(lowest, glm::distance(ship, sys.state(body, clock).position) -
                                                      sys.bodies[body].desc.radius);
                }
                REQUIRE(drive.state().arrived);
                CHECK(played < 90.0);
                CHECK(lowest > 25e3);
                const PlanetDesc& d = sys.bodies[to].desc;
                CHECK(glm::length(drive.position(clock)) ==
                      doctest::Approx(d.radius + d.maxElevation + TravelDrive::kArrivalHeight));
            }
        }
    }
}
