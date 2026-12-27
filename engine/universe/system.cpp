#include "universe/system.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace exo::universe {
namespace {

constexpr f64 kHomeDistance = 1.5e10;     // metres from a star as bright as the Sun
constexpr f64 kSunRadius = 6.96e7;        // metres at game scale: the Sun looks its real size from home
constexpr f64 kSunTemperature = 5772.0;   // kelvin
constexpr f64 kHomeYear = 48.0 * 86400.0; // seconds at the home distance from a Sun-like star

std::string makeName(Seed seed) {
    static constexpr std::array<const char*, 16> kStart = {"Va", "Ke",  "Or", "Ta",  "Ny", "Se",  "Ar", "Du",
                                                           "Il", "Mor", "Ca", "Ves", "Th", "Hal", "Ri", "Ul"};
    static constexpr std::array<const char*, 12> kMiddle = {"ra", "li", "no", "the", "va", "ri",
                                                            "do", "se", "mi", "ka",  "lo", "ne"};
    static constexpr std::array<const char*, 10> kEnd = {"n", "s", "x", "ris", "th", "a", "on", "ea", "ir", "um"};
    Random r(seed);
    std::string name = kStart[r.below(static_cast<u32>(kStart.size()))];
    name += kMiddle[r.below(static_cast<u32>(kMiddle.size()))];
    name += kEnd[r.below(static_cast<u32>(kEnd.size()))];
    return name;
}

vec3 starColor(f64 temperature) {
    // Blackbody colours in linear RGB, interpolated.
    struct Stop {
        f64 kelvin;
        vec3 color;
    };
    static const std::array<Stop, 4> kStops = {{{4500.0, {1.0f, 0.70f, 0.47f}},
                                                {5500.0, {1.0f, 0.85f, 0.72f}},
                                                {6500.0, {1.0f, 0.99f, 0.98f}},
                                                {7500.0, {0.80f, 0.85f, 1.0f}}}};
    if (temperature <= kStops.front().kelvin) return kStops.front().color;
    for (std::size_t i = 1; i < kStops.size(); ++i) {
        if (temperature > kStops[i].kelvin) continue;
        const auto t =
            static_cast<f32>((temperature - kStops[i - 1].kelvin) / (kStops[i].kelvin - kStops[i - 1].kelvin));
        return glm::mix(kStops[i - 1].color, kStops[i].color, t);
    }
    return kStops.back().color;
}

Star makeStar(Seed seed) {
    Random r(seed.child("body"));
    Star star;
    star.name = makeName(seed.child("name"));
    // Mostly Sun-like, sometimes orange or yellow-white: all can warm a living planet.
    const f64 pick = r.next01();
    star.temperature = pick < 0.3   ? r.range(4600.0, 5300.0)
                       : pick < 0.8 ? r.range(5300.0, 6000.0)
                                    : r.range(6000.0, 7000.0);
    const f64 t = star.temperature / kSunTemperature;
    star.luminosity = t * t * t * t * t * t; // close to the main sequence in this range
    // Stefan-Boltzmann: L = R^2 T^4.
    star.radius = kSunRadius * std::sqrt(star.luminosity) / (t * t);
    const f64 sunMu = kTwoPi * kTwoPi * kHomeDistance * kHomeDistance * kHomeDistance / (kHomeYear * kHomeYear);
    star.mu = sunMu * t * t; // heavier when hotter
    star.color = starColor(star.temperature);
    return star;
}

struct KindRange {
    f64 radiusLo, radiusHi, gravityLo, gravityHi;
};

KindRange rangeOf(BodyKind kind) {
    switch (kind) {
    case BodyKind::GasGiant: return {6.0e6, 11.0e6, 10.0, 24.0};
    case BodyKind::Ice: return {600e3, 1600e3, 3.0, 8.0};
    case BodyKind::Moon: return {150e3, 450e3, 1.0, 2.5};
    default: return {600e3, 2200e3, 3.0, 11.0};
    }
}

Orbit makeOrbit(Random& r, f64 distance, f64 parentMu, f64 maxEccentricity, f64 maxInclination) {
    Orbit o;
    o.semiMajorAxis = distance;
    o.eccentricity = r.range(0.0, maxEccentricity);
    o.inclination = r.range(0.0, maxInclination);
    o.ascendingNode = r.range(0.0, kTwoPi);
    o.periapsisAngle = r.range(0.0, kTwoPi);
    o.meanAnomalyAtEpoch = r.range(0.0, kTwoPi);
    o.period = orbitalPeriod(distance, parentMu);
    return o;
}

Body makeBody(Seed seed, BodyKind kind, std::string name) {
    Random r(seed.child("body"));
    const KindRange range = rangeOf(kind);
    Body b;
    b.name = std::move(name);
    b.kind = kind;
    b.landable = kind != BodyKind::GasGiant;
    b.axialTilt = r.range(0.0, 0.4);
    PlanetDesc& d = b.desc;
    d.seed = seed.child("surface");
    d.radius = r.range(range.radiusLo, range.radiusHi);
    d.surfaceGravity = r.range(range.gravityLo, range.gravityHi);
    d.rotationPeriod = r.range(0.4, 2.0) * 86400.0;
    if (b.landable) {
        d.maxElevation = std::min(12000.0, d.radius * 0.012);
        d.minElevation = -d.maxElevation;
        d.seaLevel = d.minElevation; // dry
    }
    switch (kind) {
    case BodyKind::GasGiant: d.atmosphereHeight = d.radius * 0.05; break;
    case BodyKind::Scorched:
    case BodyKind::Ice: d.atmosphereHeight = r.next01() < 0.5 ? r.range(20e3, 50e3) : 0.0; break;
    case BodyKind::Barren: d.atmosphereHeight = r.next01() < 0.3 ? r.range(20e3, 40e3) : 0.0; break;
    default: break; // moons have no air
    }
    return b;
}

// Adds the moons of the planet at `planetIndex`, keeping them clear of it and well inside the region it holds.
void addMoons(StarSystem& system, u32 planetIndex, Seed seed, u32 wanted) {
    const Body planet = system.bodies[planetIndex]; // a copy: the vector grows below
    Random r(seed.child("orbits"));
    // The Hill radius, a (mu_p / 3 mu_star)^(1/3). std::cbrt differs between C runtimes, so by Newton's method.
    const f64 ratio = planet.mu() / (3.0 * system.star.mu);
    f64 root = 0.1;
    for (int i = 0; i < 40; ++i) root = (2.0 * root + ratio / (root * root)) / 3.0;
    const f64 limit = 0.5 * planet.orbit.semiMajorAxis * root;

    f64 distance = planet.desc.radius * (planet.kind == BodyKind::GasGiant ? r.range(3.0, 4.0) : r.range(16.0, 24.0));
    if (planet.kind != BodyKind::Home && planet.kind != BodyKind::GasGiant)
        distance = planet.desc.radius * r.range(5.0, 9.0);
    for (u32 m = 0; m < wanted; ++m) {
        if (distance * 1.05 > limit) return;
        Body moon = makeBody(seed.child("moon", m), BodyKind::Moon, planet.name + " " + static_cast<char>('a' + m));
        moon.parent = static_cast<i32>(planetIndex);
        moon.orbit = makeOrbit(r, distance, planet.mu(), 0.04, 0.08);
        // Tidally locked: the same face always turns to its planet.
        moon.desc.rotationPeriod = moon.orbit.period;
        moon.axialTilt = 0.0;
        system.bodies.push_back(std::move(moon));
        distance *= r.range(1.5, 1.9);
    }
}

dvec3 tilted(const dvec3& v, f64 angle) {
    f64 s = 0.0, c = 0.0;
    sinCos(angle, s, c);
    return {v.x, c * v.y - s * v.z, s * v.y + c * v.z}; // about +X, taking +Y towards +Z
}

// Sine and cosine of the angle the body has spun through.
void spinAt(const Body& b, f64 seconds, f64& sine, f64& cosine) {
    if (b.desc.rotationPeriod != 0.0)
        sinCos(std::fmod(seconds, b.desc.rotationPeriod) / b.desc.rotationPeriod * kTwoPi, sine, cosine);
}

} // namespace

OrbitState StarSystem::state(u32 body, f64 seconds) const {
    const Body& b = bodies[body];
    OrbitState s = orbitState(b.orbit, seconds);
    if (b.parent >= 0) {
        const OrbitState p = state(static_cast<u32>(b.parent), seconds);
        s.position += p.position;
        s.velocity += p.velocity;
    }
    return s;
}

FrameMotion StarSystem::frameMotion(u32 body, f64 seconds) const {
    const Body& b = bodies[body];
    const OrbitState s = orbitState(b.orbit, seconds);
    const f64 parentTilt = b.parent >= 0 ? bodies[static_cast<std::size_t>(b.parent)].axialTilt : 0.0;
    f64 sine = 0.0, cosine = 0.0;
    sinCos(0.5 * (b.axialTilt - parentTilt), sine, cosine);
    FrameMotion m;
    m.position = tilted(s.position, -parentTilt);
    m.velocity = tilted(s.velocity, -parentTilt);
    m.orientation = dquat(cosine, sine, 0.0, 0.0); // w, x, y, z
    return m;
}

dvec3 StarSystem::toSurface(u32 body, const dvec3& v, f64 seconds) const {
    const Body& b = bodies[body];
    const dvec3 inertial = tilted(v, -b.axialTilt);
    // Undo the spin, which turns the surface counterclockwise about +Y.
    f64 s = 0.0, c = 1.0;
    spinAt(b, seconds, s, c);
    return {c * inertial.x - s * inertial.z, inertial.y, s * inertial.x + c * inertial.z};
}

dvec3 StarSystem::fromSurface(u32 body, const dvec3& v, f64 seconds) const {
    const Body& b = bodies[body];
    f64 s = 0.0, c = 1.0;
    spinAt(b, seconds, s, c);
    return tilted({c * v.x + s * v.z, v.y, -s * v.x + c * v.z}, b.axialTilt);
}

dvec3 StarSystem::sunDirection(u32 body, f64 seconds) const {
    return toSurface(body, glm::normalize(-state(body, seconds).position), seconds);
}

dvec3 StarSystem::seenFrom(u32 observer, u32 target, f64 seconds) const {
    return toSurface(observer, state(target, seconds).position - state(observer, seconds).position, seconds);
}

f64 StarSystem::sunlight(u32 body, f64 seconds) const {
    const dvec3 p = state(body, seconds).position;
    const f64 a = bodies[home].orbit.semiMajorAxis;
    return a * a / glm::dot(p, p);
}

f64 morningTime(const StarSystem& system, u32 body, const dvec3& up, f64 elevation) {
    constexpr int kSteps = 1440; // every minute of a 24-hour day
    f64 sine = 0.0, cosine = 0.0;
    sinCos(elevation, sine, cosine);
    const f64 day = system.bodies[body].desc.rotationPeriod;
    f64 best = 0.0, bestError = 1e9;
    f64 before = glm::dot(system.sunDirection(body, -day / kSteps), up);
    for (int i = 0; i < kSteps; ++i) {
        const f64 t = day * i / kSteps;
        const f64 height = glm::dot(system.sunDirection(body, t), up);
        if (height > before && std::abs(height - sine) < bestError) best = t, bestError = std::abs(height - sine);
        before = height;
    }
    return best;
}

StarSystem generateSystem(Seed seed, const PlanetDesc& home) {
    StarSystem system;
    system.seed = seed;
    system.star = makeStar(seed.child("star"));

    Random r(seed.child("layout"));
    const u32 inner = 1 + r.below(2); // planets between the star and home
    const u32 outer = 2 + r.below(3);
    const f64 homeDistance = kHomeDistance * std::sqrt(system.star.luminosity);

    std::array<f64, 8> distances{};
    distances[inner] = homeDistance;
    for (u32 i = inner; i > 0; --i) distances[i - 1] = distances[i] / r.range(1.5, 1.8);
    for (u32 i = inner + 1; i <= inner + outer; ++i) distances[i] = distances[i - 1] * r.range(1.5, 1.9);

    for (u32 i = 0; i <= inner + outer; ++i) {
        const Seed planetSeed = seed.child("planet", i);
        Random p(planetSeed.child("kind"));
        BodyKind kind = BodyKind::Home;
        if (i < inner) kind = BodyKind::Scorched;
        // The first planet past home is always solid, so there is always somewhere close to fly on to.
        else if (i == inner + 1)
            kind = BodyKind::Barren;
        // Then a gas giant, and ice or more giants beyond it.
        else if (i > inner)
            kind = i == inner + 2 || p.next01() < 0.4 ? BodyKind::GasGiant : BodyKind::Ice;

        static constexpr std::array<const char*, 8> kNumerals = {"I", "II", "III", "IV", "V", "VI", "VII", "VIII"};
        const std::string name = system.star.name + " " + kNumerals[i];
        Body b = makeBody(planetSeed, kind, name);
        if (i == inner + 1) {
            // The neighbour the game lands on: thin air, and light enough for the ship to leave again with ease.
            b.desc.atmosphereHeight = 35e3;
            b.desc.surfaceGravity = std::min(b.desc.surfaceGravity, 6.0);
        }
        Orbit orbit = makeOrbit(p, distances[i], system.star.mu, 0.05, 0.05);
        if (kind == BodyKind::Home) {
            b.desc = home;
            b.axialTilt = p.range(0.2, 0.45);
            orbit.inclination = 0.0; // home's orbit is the reference plane
            system.home = static_cast<u32>(system.bodies.size());
        }
        b.orbit = orbit;
        const auto index = static_cast<u32>(system.bodies.size());
        system.bodies.push_back(std::move(b));

        u32 moons = 0;
        if (kind == BodyKind::Home)
            moons = 1;
        else if (kind == BodyKind::GasGiant)
            moons = 1 + p.below(4);
        else if (kind != BodyKind::Scorched)
            moons = p.below(2);
        addMoons(system, index, planetSeed, moons);
        // The first gas giant's innermost moon is the other world the game lands on: ice, under thin air.
        if (i == inner + 2 && system.bodies.size() > index + 1) {
            system.iceMoon = index + 1;
            system.bodies[index + 1].desc.atmosphereHeight = 22e3;
        }
    }
    return system;
}

} // namespace exo::universe
