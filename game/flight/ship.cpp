#include "flight/ship.h"

#include "core/assert.h"
#include "physics/environment.h"

#include <algorithm>
#include <cmath>

namespace exo::flight {

using physics::ContactPoint;
using physics::Wrench;

namespace {

// A small single-seat craft, about 14 m long. Forward is -Z.
constexpr physics::MassProperties kMass{12000.0, {1.6e5, 2.0e5, 9.0e4}};

// Acceleration each set of thrusters can give, m/s^2.
constexpr f64 kMain = 40.0, kRetro = 18.0, kLiftUp = 25.0, kLiftDown = 10.0, kSide = 14.0, kBoost = 1.8;
// Terrain avoidance: from how high it watches the ground, and the climb (m/s) and braking (m/s^2) it counts on.
constexpr f64 kAvoidBelow = 2000.0, kClimbRate = 25.0, kPlannedBraking = 8.0;
constexpr f64 kLeastClearance = 8.0, kCreep = 8.0; // metres kept over a crest, and the slowest it is held to
const dvec3 kTurnRate(1.0, 0.7, 1.8);    // rad/s: pitch, yaw, roll
const dvec3 kTurnAccel(2.0, 1.4, 3.5);   // rad/s^2

const dvec3 kDragArea(14.0, 40.0, 4.0);  // drag coefficient times area along body X, Y, Z, m^2
constexpr f64 kWingArea = 30.0;          // m^2
constexpr f64 kLiftSlope = 3.0;          // per radian, up to the stall
constexpr f64 kStall = 0.35;             // radians
constexpr f64 kNoseRadius = 2.0;         // m
constexpr f64 kHeatLimit = 1400.0;       // kelvin the hull takes without harm

constexpr f64 kClimbSpeed = 900.0;       // m/s: the fastest assisted climb, reached where the air is thin
constexpr f64 kSinkSpeed = 300.0;        // m/s: and the fastest descent that can be asked for
constexpr f64 kClimbThrust = 90.0;       // m/s^2 of lift while holding up with the engine core, to get through thick air
constexpr f64 kSoftLanding = 4.0;        // m/s: no damage
constexpr f64 kFatalImpact = 30.0;       // m/s
constexpr f64 kBump = 10.0;              // m/s into the station without damage
constexpr f64 kMaxSpaceSpeed = 4500.0;   // m/s

// Feet first, then the parts that should never touch.
const ContactPoint kGear[] = {
    {{0.0, -Ship::kGearHeight, -4.5}, 2.6e5, 6.0e4, 0.9},
    {{-3.0, -Ship::kGearHeight, 2.25}, 2.6e5, 6.0e4, 0.9},
    {{3.0, -Ship::kGearHeight, 2.25}, 2.6e5, 6.0e4, 0.9},
};
const ContactPoint kHull[] = {
    {{0.0, -1.0, -6.8}, 6.0e5, 1.2e5, 0.6}, {{-1.5, -1.2, 0.0}, 6.0e5, 1.2e5, 0.6},
    {{1.5, -1.2, 0.0}, 6.0e5, 1.2e5, 0.6},  {{-5.5, -0.4, 3.0}, 6.0e5, 1.2e5, 0.6},
    {{5.5, -0.4, 3.0}, 6.0e5, 1.2e5, 0.6},  {{0.0, -1.0, 6.5}, 6.0e5, 1.2e5, 0.6},
    {{0.0, 1.8, -1.0}, 6.0e5, 1.2e5, 0.6},  {{0.0, 2.4, 6.0}, 6.0e5, 1.2e5, 0.6},
};
constexpr size_t kGearCount = std::size(kGear);
constexpr size_t kContactCount = kGearCount + std::size(kHull);

// Full throttle, assisted: brisk near the ground, orbital speed by the top of the air.
f64 assistedSpeedLimit(f64 clearance) { return std::clamp(150.0 + 0.065 * clearance, 150.0, kMaxSpaceSpeed); }

} // namespace

PlanetFrames PlanetFrames::create(FrameTree& tree, FrameId parent, const PlanetDesc& planet) {
    PlanetFrames f;
    f.inertial = tree.create(parent);
    f.surface = tree.create(f.inertial);
    f.setTime(tree, planet, 0.0);
    return f;
}

void PlanetFrames::setTime(FrameTree& tree, const PlanetDesc& planet, f64 seconds) const {
    FrameMotion m;
    if (planet.rotationPeriod != 0.0) {
        const f64 rate = 6.283185307179586 / planet.rotationPeriod;
        m.angularVelocity = dvec3(0.0, rate, 0.0);
        m.orientation = glm::angleAxis(std::fmod(rate * seconds, 6.283185307179586), dvec3(0, 1, 0));
    }
    tree.setMotion(surface, m);
}

Ship::Ship(const PlanetSurface& surface, FrameTree& frames, PlanetFrames planetFrames)
    : m_surface(surface), m_frames(frames), m_planetFrames(planetFrames), m_contacts(kContactCount) {
    m_body.frame = planetFrames.surface;
    m_body.position = dvec3(surface.desc().radius + surface.desc().maxElevation, 0.0, 0.0);
    m_previous = m_current = m_body;
}

KinematicState Ship::surfaceState() const { return m_frames.convert(m_body, m_planetFrames.surface); }

KinematicState Ship::interpolated(f64 alpha) const {
    KinematicState s = m_current;
    s.position = glm::mix(m_previous.position, m_current.position, alpha);
    s.orientation = glm::slerp(m_previous.orientation, m_current.orientation, alpha);
    return s;
}

std::vector<ShipEvent> Ship::takeEvents() {
    std::vector<ShipEvent> out;
    out.swap(m_events);
    return out;
}

void Ship::toggleGear() {
    if (m_landed) return;
    m_gearDown = !m_gearDown;
    m_gearChosen = true;
}

void Ship::placeAbove(const dvec3& direction, f64 clearance, f64 heading) {
    const dvec3 up = glm::normalize(direction);
    const TangentFrame t = tangentFrame(up);
    const dvec3 forward = t.north * std::cos(heading) + t.east * std::sin(heading);
    const dvec3 right = glm::cross(forward, up);
    m_body = {};
    m_body.frame = m_planetFrames.surface;
    m_body.orientation = glm::quat_cast(dmat3(right, up, -forward));
    m_body.position = up * (physics::groundRadius(m_surface, up) + clearance + kGearHeight);
    std::fill(m_contacts.begin(), m_contacts.end(), physics::ContactState{});
    m_landed = m_grounded = clearance <= 0.0;
    m_touchSpeed = 0;
    m_gearDown = clearance < 150.0;
    m_gearChosen = false;
    m_throttle = 0;
    m_restTime = 0;
    m_climb = -1e30;
    m_travel = 1;
    m_impactTime = 0;
    m_temperature = 0;
    measure();
    m_inAir = m_telemetry.altitude < m_surface.desc().atmosphereHeight;
    m_telemetry.onGround = m_landed;
    m_previous = m_current = m_body;
}

bool Ship::park(const dvec3& direction, f64 heading) {
    const bool pilot = m_pilot;
    m_pilot = false;
    placeAbove(direction, 0.3, heading);
    for (int i = 0; i < 600 && !m_landed; ++i) step({}, 1.0 / 60.0);
    m_pilot = pilot;
    m_events.clear();
    m_previous = m_current;
    return m_landed;
}

ShipState Ship::state() const {
    const KinematicState s = surfaceState();
    return {s.position, s.velocity, s.orientation, s.angularVelocity, m_throttle, m_hull, m_gearDown, m_landed, m_assist};
}

void Ship::restore(const ShipState& s) {
    m_body = {m_planetFrames.surface, s.position, s.velocity, s.orientation, s.angularVelocity};
    std::fill(m_contacts.begin(), m_contacts.end(), physics::ContactState{});
    m_throttle = s.throttle;
    m_hull = s.hull;
    m_gearDown = s.gearDown || s.landed; // nothing lands on its belly and stays in one piece
    m_landed = m_grounded = s.landed;
    m_touchSpeed = 0;
    m_assist = s.assist;
    m_gearChosen = false;
    m_restTime = 0;
    m_impactTime = 0;
    m_temperature = 0;
    m_events.clear();
    measure();
    if (tilt() >= kUprightTilt) m_landed = m_grounded = false;
    m_inAir = m_telemetry.altitude < m_surface.desc().atmosphereHeight;
    m_telemetry.onGround = m_landed;
    m_previous = m_current = m_body;
}

bool Ship::canDisembark() const {
    return m_landed && !destroyed() && !m_telemetry.onWater && tilt() < kUprightTilt;
}

dvec3 Ship::hatchPosition() const {
    const KinematicState s = surfaceState();
    return s.position + s.orientation * dvec3(-2.0, -1.0, -1.0);
}

KinematicState Ship::exitPoint() const {
    const KinematicState s = surfaceState();
    const dvec3 up = glm::normalize(s.position + s.orientation * dvec3(-4.5, 0.0, -1.0));
    const TangentFrame t = tangentFrame(up);
    // Face away from the ship.
    dvec3 forward = s.orientation * dvec3(-1.0, 0.0, 0.0);
    forward -= up * glm::dot(forward, up);
    const f64 length = glm::length(forward);
    forward = length > 1e-6 ? forward / length : t.east;
    KinematicState out;
    out.frame = m_planetFrames.surface;
    out.position = up * physics::groundRadius(m_surface, up);
    out.orientation = glm::quat_cast(dmat3(glm::cross(forward, up), up, -forward));
    return out;
}

f64 Ship::tilt() const {
    const KinematicState s = surfaceState();
    const f64 cosine = glm::dot(s.orientation * dvec3(0, 1, 0), glm::normalize(s.position));
    return std::acos(std::clamp(cosine, -1.0, 1.0));
}

void Ship::damage(f64 amount) {
    if (amount <= 0.0 || m_hull <= 0.0) return;
    m_hull = std::max(0.0, m_hull - amount / tune.armour);
    if (m_hull <= 0.0) emit(ShipEventType::Destroyed);
}

void Ship::impact(f64 speed, f64 harmless) {
    if (speed <= harmless) return;
    const f64 amount = (speed - harmless) / (kFatalImpact - harmless);
    if (m_impactTime <= 0.0) {
        m_impactDamage = 0.0;
        emit(ShipEventType::HardImpact, speed);
    }
    m_impactTime = 0.5;
    if (amount <= m_impactDamage) return;
    damage(amount - m_impactDamage);
    m_impactDamage = amount;
}

void Ship::measure() {
    const PlanetDesc& planet = m_surface.desc();
    const KinematicState s = surfaceState();
    const f64 radius = glm::length(s.position);
    const dvec3 up = s.position / radius;
    m_telemetry.altitude = radius - planet.radius;
    const f64 ground = physics::groundRadius(m_surface, up);
    m_telemetry.groundClearance = radius - ground - kGearHeight;
    m_telemetry.speed = glm::length(s.velocity);
    m_telemetry.verticalSpeed = glm::dot(s.velocity, up);
    m_telemetry.airDensity = physics::airDensity(planet, m_telemetry.altitude);
    m_telemetry.speedLimit = assistedSpeedLimit(std::max(0.0, m_telemetry.groundClearance)) * tune.speed;
    if (!upgrades.engineCore) m_telemetry.speedLimit = std::min(m_telemetry.speedLimit, kHopSpeed);
    m_telemetry.onWater = planet.hasOcean && ground <= planet.radius + planet.seaLevel &&
                          m_telemetry.groundClearance < 1.0;

    // The slope across the spread of the gear.
    m_telemetry.slope = 0.0;
    if (m_telemetry.groundClearance < 30.0) {
        constexpr f64 kReach = 4.0; // metres either side
        const TangentFrame t = tangentFrame(up);
        const auto at = [&](const dvec3& offset) {
            return physics::groundRadius(m_surface, glm::normalize(up * radius + offset * kReach));
        };
        const f64 east = at(t.east) - at(-t.east), north = at(t.north) - at(-t.north);
        m_telemetry.slope = std::hypot(east, north) / (2.0 * kReach);
    }
    m_telemetry.tooSteep = m_telemetry.slope > kSteepestLanding;
}

// Assisted flight does not fly into hills: it lifts off before moving, climbs for what is coming, and holds back
// where the ground rises faster than it can climb.
void Ship::lookAhead(const ShipControls& c) {
    m_climb = -1e30;
    m_travel = 1.0;
    const f64 commanded = std::hypot(m_throttle * m_telemetry.speedLimit, c.strafe * std::min(m_telemetry.speedLimit, 40.0));
    // Slow manoeuvring needs no help, and pressing down at low speed means the pilot wants to land. At speed,
    // pressing down only brings the ship closer to the ground.
    const bool descending = c.lift < -0.05;
    if (!m_assist || (commanded < 3.0 && m_telemetry.speed < 30.0) ||
        (descending && std::max(commanded, m_telemetry.speed) < 30.0) || m_telemetry.groundClearance > kAvoidBelow)
        return;
    const KinematicState s = surfaceState();
    const f64 wanted = (descending ? 0.5 : 1.0) *
                       std::min(30.0, 3.0 + 0.3 * std::max(m_telemetry.speed, std::min(commanded, 60.0)));
    for (const f64 seconds : {0.0, 0.5, 1.0, 2.0, 3.5}) {
        const dvec3 ahead = s.position + s.velocity * seconds;
        const dvec3 up = glm::normalize(ahead);
        const f64 target = physics::groundRadius(m_surface, up) + kGearHeight + wanted;
        m_climb = std::max(m_climb, (target - glm::length(s.position)) / std::max(seconds, 1.0));
    }
    m_travel = std::clamp(m_telemetry.groundClearance / 3.0, 0.0, 1.0);

    // Further out, along the way it is going or is about to: what is too high to climb over at this speed.
    const dvec3 here = glm::normalize(s.position);
    dvec3 way = s.velocity - here * glm::dot(s.velocity, here);
    if (glm::length(way) < 20.0) {
        way = s.orientation * dvec3(c.strafe, 0.0, -m_throttle);
        way -= here * glm::dot(way, here);
    }
    if (glm::length(way) < 1e-6) return;
    way = glm::normalize(way);
    const f64 radius = glm::length(s.position);
    f64 fastest = 1e30;
    for (const f64 distance : {80.0, 160.0, 260.0, 380.0, 520.0, 700.0, 900.0, 1150.0, 1450.0, 1800.0, 2200.0}) {
        const f64 ground = physics::groundRadius(m_surface, glm::normalize(s.position + way * distance));
        const f64 rise = ground + kGearHeight + kLeastClearance - radius;
        if (rise <= 0.0) continue;
        // Slow enough to gain that height before arriving, or else to be able to brake down to that speed.
        // The engines take about a second to answer, which is that much less room.
        const f64 room = std::max(0.0, distance - m_telemetry.speed * 1.0);
        const f64 there = kClimbRate * room / rise;
        m_climb = std::max(m_climb, std::min(kClimbRate, rise * m_telemetry.speed / distance));
        fastest = std::min(fastest, std::max(kCreep, std::sqrt(there * there + 2.0 * kPlannedBraking * room)));
    }
    const f64 asked = std::max(commanded * (c.boost ? 1.3 : 1.0), 1.0);
    m_travel = std::min(m_travel, fastest / asked);
}

void Ship::chooseFrame() {
    const PlanetDesc& planet = m_surface.desc();
    const f64 altitude = glm::length(m_body.position) - planet.radius; // both frames share the planet's centre
    const f64 edge = std::max(planet.atmosphereHeight, planet.maxElevation);
    if (inSurfaceFrame() && altitude > edge + 4000.0)
        m_body = m_frames.convert(m_body, m_planetFrames.inertial);
    else if (!inSurfaceFrame() && altitude < edge + 2000.0)
        m_body = m_frames.convert(m_body, m_planetFrames.surface);
}

void Ship::step(const ShipControls& input, f64 dt) {
    EXO_ASSERT(dt > 0.0 && dt < 0.1);
    m_previous = m_current;
    const ShipControls c = m_pilot && !destroyed() ? input : ShipControls{};
    m_throttle = m_pilot ? std::clamp(c.throttle, -0.25, 1.0) : 0.0;

    const bool wantsToMove = std::abs(c.throttle) > 0.02 || c.lift > 0.05;
    if (m_landed) {
        if (!wantsToMove) { // asleep on its gear: nothing can make it creep
            m_current = m_body = surfaceState();
            m_body.velocity = m_body.angularVelocity = dvec3(0.0);
            m_current = m_body;
            measure();
            m_telemetry.onGround = true;
            return;
        }
        m_landed = false;
        m_restTime = 0;
    }

    chooseFrame();
    lookAhead(c);
    // Ground contact needs short steps: the springs are stiff, and a fast ship moves metres per step.
    const bool nearGround = m_telemetry.groundClearance < 30.0 + m_telemetry.speed * 0.5;
    const int substeps = nearGround ? 8 : 1;
    for (int i = 0; i < substeps; ++i) substep(c, dt / substeps);
    if (m_station) {
        KinematicState ship = surfaceState();
        if (glm::distance(ship.position, m_station->position) < 1000.0) {
            const dvec3 before = ship.position;
            const f64 into = collide(*m_station, m_previous.position, ship);
            if (ship.position != before || into > 0.0) m_body = m_frames.convert(ship, m_body.frame);
            impact(into, kBump);
        }
    }

    measure();
    const PlanetDesc& planet = m_surface.desc();
    m_impactTime = std::max(0.0, m_impactTime - dt);

    // Heat builds and fades over a few seconds.
    const f64 target = physics::heatingTemperature(m_telemetry.airDensity, m_telemetry.speed, kNoseRadius, 250.0);
    if (m_temperature <= 0.0) m_temperature = 250.0;
    m_temperature += (target - m_temperature) * std::min(1.0, dt / 4.0);
    m_telemetry.noseTemperature = m_temperature;
    damage((m_temperature - kHeatLimit) * 3e-5 * dt);

    const f64 top = planet.atmosphereHeight;
    if (!m_inAir && m_telemetry.altitude < top - 250.0) {
        m_inAir = true;
        if (top > 0.0) emit(ShipEventType::EnteredAtmosphere);
    } else if (m_inAir && m_telemetry.altitude > top + 250.0) {
        m_inAir = false;
        if (top > 0.0) emit(ShipEventType::ReachedOrbit);
    }

    // Gear follows the flight unless the pilot has moved it.
    if (m_assist && !m_gearChosen) {
        if (!m_gearDown && m_telemetry.groundClearance < 60.0 && m_telemetry.speed < 60.0) m_gearDown = true;
        else if (m_gearDown && (m_telemetry.groundClearance > 90.0 || m_telemetry.speed > 75.0)) m_gearDown = false;
    }

    // Waking the engines is not taking off: the ship has to leave the ground.
    if (m_grounded && !m_telemetry.onGround && m_telemetry.groundClearance > 1.0) {
        m_grounded = false;
        m_touchSpeed = 0;
        emit(ShipEventType::TookOff);
    }

    const bool still = m_telemetry.onGround && !(m_assist && m_pilot && m_telemetry.tooSteep) && m_telemetry.speed < 0.3 &&
                       glm::length(m_body.angularVelocity) < 0.05 && !wantsToMove && tilt() < kUprightTilt;
    m_restTime = still ? m_restTime + dt : 0.0;
    if (m_restTime > 0.5) {
        m_landed = true;
        m_gearChosen = false;
        if (!m_grounded && !destroyed()) emit(ShipEventType::Landed, m_touchSpeed);
        m_grounded = true;
    }
    m_current = surfaceState();
}

void Ship::substep(const ShipControls& c, f64 dt) {
    const PlanetDesc& planet = m_surface.desc();
    const bool rotating = inSurfaceFrame();
    const f64 spin = planet.rotationPeriod != 0.0 ? 6.283185307179586 / planet.rotationPeriod : 0.0;
    const dvec3 omega(0.0, spin, 0.0);

    const f64 radius = glm::length(m_body.position);
    const dvec3 up = m_body.position / radius;
    const dvec3 groundVelocity = rotating ? dvec3(0.0) : glm::cross(omega, m_body.position);
    const dvec3 relative = m_body.velocity - groundVelocity; // the air turns with the planet

    dvec3 natural = physics::gravity(planet, m_body.position);
    if (rotating) // Coriolis and centrifugal
        natural += -2.0 * glm::cross(omega, m_body.velocity) - glm::cross(omega, glm::cross(omega, m_body.position));

    const dquat toBody = glm::conjugate(m_body.orientation);
    const dvec3 airVelocity = toBody * relative; // body axes
    const f64 speed = glm::length(airVelocity);
    const f64 density = physics::airDensity(planet, radius - planet.radius);

    Wrench wrench;
    dvec3 aero(0.0); // body axes, N
    if (density > 0.0 && speed > 0.1) {
        aero = -0.5 * density * speed * kDragArea * airVelocity;
        const f64 attack = std::atan2(-airVelocity.y, -airVelocity.z);
        const f64 magnitude = std::abs(attack);
        if (magnitude < 1.5707963267948966) {
            const f64 coefficient =
                kLiftSlope * (magnitude < kStall ? attack
                                                 : std::copysign(kStall * std::max(0.0, 1.0 - (magnitude - kStall) / 0.5),
                                                                 attack));
            const dvec3 direction = glm::cross(dvec3(1, 0, 0), airVelocity / speed);
            aero += direction * (0.5 * density * speed * speed * kWingArea * coefficient);
        }
        wrench.force += m_body.orientation * aero;
    }

    const bool gear = m_gearDown;
    bool touching = false;
    for (size_t i = 0; i < kContactCount; ++i) {
        const bool isGear = i < kGearCount;
        if (isGear && !gear) {
            m_contacts[i].touching = false;
            continue;
        }
        // Contact is computed where the ground stands still.
        if (radius > planet.radius + planet.maxElevation + 20.0 || !rotating) break;
        const ContactPoint& point = isGear ? kGear[i] : kHull[i - kGearCount];
        const physics::ContactResult hit = physics::applyContact(m_surface, m_body, point, m_contacts[i], wrench);
        if (!hit.touching) continue;
        touching = true;
        // Feet absorb a firm landing; anything else hitting at the same speed does not.
        if (!m_grounded) m_touchSpeed = std::max(m_touchSpeed, hit.impactSpeed);
        impact(hit.impactSpeed, isGear ? kSoftLanding : 1.5);
    }
    m_telemetry.onGround = touching;

    // --- thrusters ---
    const f64 boost = c.boost ? kBoost : 1.0;
    dvec3 thrust(0.0); // body axes, m/s^2
    const bool holdOff = m_assist && m_telemetry.tooSteep; // it would slide or topple
    const bool idle = !m_pilot || destroyed() ||
                      (touching && !holdOff && std::abs(m_throttle) <= 0.02 && c.lift <= 0.05); // settle onto the feet
    const f64 clearance = radius - physics::groundRadius(m_surface, up) - kGearHeight;
    if (!idle && m_assist) {
        const f64 limit = m_telemetry.speedLimit > 0.0 ? m_telemetry.speedLimit : assistedSpeedLimit(clearance);
        const f64 slow = std::min(limit, 40.0); // strafing and lift
        dvec3 wanted = m_body.orientation * dvec3(c.strafe * slow, 0.0, -m_throttle * limit * (c.boost ? 1.3 : 1.0));
        wanted += up * (c.lift * std::clamp(clearance * 0.2, 6.0, c.lift > 0.0 ? kClimbSpeed : kSinkSpeed));
        const f64 planned = glm::dot(wanted, up);
        wanted = (wanted - up * planned) * m_travel + up * std::max(planned, m_climb);
        // Never come down faster than the ground allows, nor faster than the engines can stop from: with no air to
        // help, a fall from high up cannot be braked in the last few hundred metres.
        const f64 height = std::max(0.0, clearance);
        const f64 sink = std::max(2.0, std::min(height * 0.2, std::sqrt(2.0 * kPlannedBraking * height)));
        const f64 vertical = glm::dot(wanted, up);
        if (vertical < -sink) wanted += up * (-sink - vertical);
        // High enough that the nose, 7 m ahead of the centre, stays out of the slope.
        const f64 hover = 7.0 * m_telemetry.slope;
        if (holdOff && clearance < hover) {
            const f64 rise = glm::dot(wanted, up), least = hover - clearance;
            if (rise < least) wanted += up * (least - rise);
        }
        if (!upgrades.engineCore && clearance > kHopCeiling) {
            const f64 rise = glm::dot(wanted, up);
            if (rise > 0.0) wanted -= up * rise;
        }
        // Coming in on a place above the air, no faster than one can stop there. Flying away is left alone.
        if (m_station && m_slowForBerth && radius - planet.radius > planet.atmosphereHeight) {
            KinematicState there;
            there.frame = m_planetFrames.surface;
            there.position = m_station->berth;
            const dvec3 to = m_frames.convert(there, m_body.frame).position - m_body.position;
            const f64 distance = glm::length(to), asked = glm::length(wanted), most = approachSpeed(distance);
            if (distance < kApproachRange && asked > most && glm::dot(wanted, to) > 0.5 * asked * distance)
                wanted *= most / asked;
        }
        const dvec3 needed = (wanted - relative) * 1.2 - natural - (m_body.orientation * aero) / kMass.mass;
        thrust = toBody * needed;
    } else if (!idle) {
        thrust = dvec3(c.strafe * kSide, c.lift * (c.lift > 0 ? kLiftUp : kLiftDown),
                       -m_throttle * (m_throttle > 0 ? kMain : kRetro));
        thrust *= boost;
    }
    if (!idle) {
        thrust.x = std::clamp(thrust.x, -kSide * boost, kSide * boost);
        const bool climbing = m_assist && upgrades.engineCore && c.lift > 0.5;
        thrust.y = std::clamp(thrust.y, -kLiftDown * boost, (climbing ? kClimbThrust : kLiftUp) * boost);
        thrust.z = std::clamp(thrust.z, -kMain * boost, kRetro * boost);
        if (!upgrades.engineCore) {
            // A damaged drive: it cannot push the ship up past the hop ceiling, or along past hop speed.
            dvec3 world = m_body.orientation * thrust;
            const f64 rise = glm::dot(world, up);
            if (clearance > kHopCeiling && glm::dot(relative, up) >= 0.0 && rise > 0.0) world -= up * rise;
            const dvec3 along = relative - up * glm::dot(relative, up);
            const f64 horizontal = glm::length(along);
            if (horizontal > kHopSpeed) {
                const f64 push = glm::dot(world, along / horizontal);
                if (push > 0.0) world -= along / horizontal * push;
            }
            thrust = toBody * world;
        }
        wrench.force += m_body.orientation * thrust * kMass.mass;
    }

    // --- attitude: the stick asks for turn rates ---
    dvec3 rate = toBody * m_body.angularVelocity;
    if (!destroyed() && !(touching && idle)) {
        dvec3 wanted = dvec3(c.pitch, c.yaw, c.roll) * kTurnRate;
        // Near the ground with the gear out, assistance keeps the ship level.
        // An overturned ship rights itself the same way once the engines are asked to lift it.
        const bool overturned = std::acos(std::clamp(glm::dot(m_body.orientation * dvec3(0, 1, 0), up), -1.0, 1.0)) >
                                kUprightTilt;
        if (m_assist && clearance < 100.0 && (m_gearDown || overturned)) {
            const dvec3 tilt = toBody * glm::cross(m_body.orientation * dvec3(0, 1, 0), up);
            if (std::abs(c.pitch) < 0.05) wanted.x = std::clamp(tilt.x * 1.5, -0.6, 0.6);
            if (std::abs(c.roll) < 0.05) wanted.z = std::clamp(tilt.z * 1.5, -0.8, 0.8);
        }
        const dvec3 accel = glm::clamp((wanted - rate) * 4.0, -kTurnAccel, kTurnAccel);
        wrench.torque += m_body.orientation * (accel * kMass.inertia + glm::cross(rate, kMass.inertia * rate));
    }
    // Fins pull the nose into the airflow, strongly enough to feel and weakly enough to overrule.
    if (density > 0.0 && speed > 20.0) {
        const dvec3 weathervane = glm::cross(dvec3(0, 0, -1), airVelocity / speed);
        wrench.torque += m_body.orientation * (weathervane * std::min(2.0e4, 0.5 * density * speed * speed));
    }

    physics::integrate(m_body, kMass, wrench, natural, dt);

    // A ship going fast enough to pass through the springs has hit the ground.
    if (rotating) {
        const f64 now = glm::length(m_body.position);
        if (now < planet.radius + planet.maxElevation) {
            const dvec3 direction = m_body.position / now;
            const f64 ground = physics::groundRadius(m_surface, direction);
            if (now < ground) {
                const f64 into = -glm::dot(m_body.velocity, direction);
                impact(into, kSoftLanding);
                m_body.position = direction * (ground + kGearHeight);
                m_body.velocity = dvec3(0.0);
            }
        }
    }
}

} // namespace exo::flight
