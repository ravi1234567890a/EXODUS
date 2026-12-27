#include "ship_mode.h"

#include "core/log.h"
#include "flight/ship_shape.h"
#include "model_mesh.h"

#include <cmath>
#include <imgui.h>

namespace exo::game {
namespace {

render::MeshData meshOf(const flight::Shape& shape) {
    render::MeshData mesh;
    mesh.indices = shape.indices;
    mesh.vertices.reserve(shape.vertices.size());
    for (const flight::ShapeVertex& v : shape.vertices) {
        const vec3 other = std::abs(v.normal.y) < 0.9f ? vec3(0, 1, 0) : vec3(1, 0, 0);
        const vec3 tangent = glm::normalize(glm::cross(other, v.normal));
        mesh.vertices.push_back({v.position, render::packOctahedral(v.normal), {v.position.x, v.position.z},
                                 render::packTangent(tangent, false), ~0u});
    }
    return mesh;
}

// The ship's body as far as a walker is concerned: the fuselage, from nose to tail. One can walk under the wings.
constexpr f64 kHull[] = {-5.0, -3.0, -1.0, 1.0, 3.0, 5.0}; // metres along the body

gameplay::ShipEvent toGameplay(flight::ShipEventType type) {
    switch (type) {
    case flight::ShipEventType::EnteredAtmosphere: return gameplay::ShipEvent::EnteredAtmosphere;
    case flight::ShipEventType::ReachedOrbit: return gameplay::ShipEvent::ReachedOrbit;
    case flight::ShipEventType::Landed: return gameplay::ShipEvent::Landed;
    case flight::ShipEventType::TookOff: return gameplay::ShipEvent::TookOff;
    case flight::ShipEventType::HardImpact: return gameplay::ShipEvent::HardImpact;
    case flight::ShipEventType::Destroyed: break;
    }
    return gameplay::ShipEvent::Destroyed;
}

} // namespace

Result<std::unique_ptr<ShipMode>> ShipMode::create(render::Renderer& renderer, FrameTree& frames,
                                                   flight::PlanetFrames planetFrames, PlanetView& view, Input& input,
                                                   const Config& settings, const std::string& assetDirectory) {
    std::unique_ptr<ShipMode> mode(new ShipMode(renderer, frames, planetFrames, view));

    auto first = mode->loadLook(assetDirectory, "ship");
    if (first) mode->m_first = std::move(*first);
    if (auto colliders = physics::loadColliders(assetDirectory + "/collision/ship.ini"); !first) {
        // Without the model the walker goes round the plain shape.
    } else if (!colliders) {
        LOG_WARN("ship", "walked round as a plain shape: {}", colliders.error());
    } else if (!colliders->contains("hull")) {
        LOG_WARN("ship", "walked round as a plain shape: collision/ship.ini has no [hull]");
    } else {
        mode->m_hullSolid = std::move((*colliders)["hull"]);
        mode->m_gearSolid = std::move((*colliders)["gear"]);
    }
    if (const Status model = first ? Status(Ok{}) : Status(Error{first.error()}); !model) {
        LOG_WARN("ship", "drawn as a plain shape: {}", model.error());
        MaterialDef paint;
        paint.baseColor = vec3(0.55f, 0.57f, 0.6f);
        paint.metallic = 0.7f;
        paint.roughness = 0.45f;
        const render::MaterialHandle material = mode->m_assets.material(paint);
        auto hull = mode->m_assets.mesh(meshOf(flight::makeShipShape(false)));
        if (!hull) return Error{hull.error()};
        auto withGear = mode->m_assets.mesh(meshOf(flight::makeShipShape(true)));
        if (!withGear) return Error{withGear.error()};
        mode->m_first.hull = {{0.0f, {{*hull, material}}}};
        mode->m_first.gear = {{0.0f, {{*withGear, material}}}};
        mode->m_standIn = true;
    }

    flight::FlightInput::bind(input, settings);
    Config defaults;
    defaults.set("bindings.debug.free_camera", "key:F2, pad:4");
    defaults.set("bindings.ship.capture_mouse", "mouse:1");
    defaults.set("bindings.ship.release_mouse", "key:Escape");
    for (const auto& [action, keys] : {std::pair{"walk.forward", "key:W, key:S*-1, axis:1*-1"},
                                       {"walk.right", "key:D, key:A*-1, axis:0"},
                                       {"walk.run", "key:Left Shift, pad:7"},
                                       {"walk.jump", "key:Space, pad:1"},
                                       {"walk.turn", "axis:2"},
                                       {"walk.tilt", "axis:3"},
                                       {"player.board", "key:B, pad:6"}})
        defaults.set(std::string("bindings.") + action, keys);
    input.loadBindings(defaults);
    input.loadBindings(settings);

    mode->m_coreFromStart = settings.getBool("game.engine_core", false);
    mode->setEngineCore(false);
    flight::parkNear(mode->m_ship, *mode->m_surface, view.position());
    mode->m_drawn = mode->m_ship.interpolated(1.0);
    return mode;
}

Status ShipMode::loadBike(const std::string& assetDirectory) {
    auto model = loadModel(assetDirectory + "/models/hover_bike.emodel");
    if (!model) {
        LOG_WARN("bike", "the hover bike is not drawn: {}", model.error());
        return Ok{};
    }
    std::vector<render::MaterialHandle> materials;
    for (const std::string& name : model->materials) {
        auto material = m_assets.modelMaterial(assetDirectory, name);
        if (!material) return Error{material.error()};
        materials.push_back(*material);
    }
    // One bike, seldom far away: the finest level of detail will do.
    const ModelLod& lod = model->variants.at(0).lods.at(0);
    for (const ModelSubmesh& submesh : lod.submeshes) {
        auto mesh = m_assets.mesh(submeshData(lod, submesh));
        if (!mesh) return Error{mesh.error()};
        m_bikeParts.push_back({*mesh, materials.at(submesh.material)});
    }
    return Ok{};
}

Result<ShipMode::Look> ShipMode::loadLook(const std::string& assetDirectory, const std::string& name) {
    auto model = loadModel(assetDirectory + "/models/" + name + ".emodel");
    if (!model) return Error{model.error()};
    std::vector<render::MaterialHandle> materials;
    for (const std::string& material : model->materials) {
        auto handle = m_assets.modelMaterial(assetDirectory, material);
        if (!handle) return Error{handle.error()};
        materials.push_back(*handle);
    }
    Look look;
    for (const ModelVariant& variant : model->variants) {
        std::vector<Level>& out = variant.name == "gear" ? look.gear : look.hull;
        for (const ModelLod& lod : variant.lods) {
            Level level{lod.error, {}};
            for (const ModelSubmesh& submesh : lod.submeshes) {
                auto mesh = m_assets.mesh(submeshData(lod, submesh));
                if (!mesh) return Error{mesh.error()};
                level.parts.push_back({*mesh, materials.at(submesh.material)});
            }
            out.push_back(std::move(level));
        }
    }
    return look;
}

Status ShipMode::loadShips(const std::string& assetDirectory, const std::vector<std::string>& models) {
    for (const std::string& name : models) {
        if (name == "ship" || m_looks.contains(name)) continue;
        auto look = loadLook(assetDirectory, name);
        if (!look) {
            LOG_WARN("ship", "{} is drawn as the first ship: {}", name, look.error());
            continue;
        }
        m_looks.emplace(name, std::move(*look));
    }
    return Ok{};
}

void ShipMode::setShipType(const std::string& model, const flight::ShipTune& tune) {
    m_flown = model;
    m_ship.tune = tune;
}

void ShipMode::fixedUpdate(f64 step) {
    if (m_free) return;
    m_time += step;
    m_planetFrames.setTime(m_frames, m_surface->desc(), m_time);
    if (m_docking)
        stepDocked(step);
    else
        m_ship.step(m_onFoot ? flight::ShipControls{} : m_input.controls(), step);
    if (m_riding) {
        stepBike(step);
    } else {
        if (m_bikePlaced) m_bike.step({}, {}, step);
        if (m_onFoot) stepWalker(step);
    }
    m_wrecked = m_ship.destroyed() ? m_wrecked + step : 0.0;
    if (m_wrecked > kWreckSeconds) replaceWreck();
}

// Held by the station's clamps: nothing flies it.
void ShipMode::stepDocked(f64 step) {
    m_docking->seconds += step;
    const KinematicState pose = flight::dockingPose(*m_station, m_docking->from, m_docking->seconds);
    flight::ShipState state = m_ship.state();
    state.position = pose.position;
    state.orientation = pose.orientation;
    state.velocity = state.angularVelocity = dvec3(0.0);
    state.throttle = 0.0;
    state.gearDown = state.landed = false;
    m_ship.restore(state);
}

void ShipMode::setStation(const std::optional<flight::StationSite>& station, bool open) {
    m_station = station;
    m_stationOpen = open;
    if (!station) m_docking.reset();
    m_ship.setStation(station, open);
}

void ShipMode::gatherObstacles(const dvec3& near, f64 radius) {
    m_solids.clear();
    m_view.solidsNear(near, radius, m_solids);
    m_obstacles.clear();
    for (const scatter::Solid& s : m_solids) m_obstacles.push_back({s.base, s.radius, s.height});
}

void ShipMode::addShipObstacles() {
    const KinematicState ship = m_ship.surfaceState();
    for (const f64 along : kHull) {
        const dvec3 middle = ship.position + ship.orientation * dvec3(0.0, 0.0, along);
        const dvec3 up = glm::normalize(middle);
        m_obstacles.push_back({middle - up * 1.2, 1.2, 2.6}); // belly to back
    }
}

void ShipMode::addShipHulls() {
    const KinematicState ship = m_ship.surfaceState();
    m_walkerHulls.push_back({&m_hullSolid, ship.position, ship.orientation});
    if (m_ship.gearDown() && !m_gearSolid.boxes.empty())
        m_walkerHulls.push_back({&m_gearSolid, ship.position, ship.orientation});
}

void ShipMode::stepWalker(f64 step) {
    gatherObstacles(m_walker.feet(), 8.0);
    m_walkerHulls = m_hulls;
    if (m_hullSolid.boxes.empty()) addShipObstacles();
    else addShipHulls();
    if (m_bikePlaced) {
        const dvec3 up = glm::normalize(m_bike.position());
        m_obstacles.push_back({m_bike.position() - up * flight::Bike::kRideHeight, 0.7, 1.4});
    }
    m_walker.step(m_walk, m_obstacles, step, m_walkerHulls);
    m_walk.jump = false;
}

void ShipMode::stepBike(f64 step) {
    gatherObstacles(m_bike.position(), 8.0);
    addShipObstacles(); // the bike is kept further off than the walker: its lift cannot work under the hull
    m_bike.step(m_ride, m_obstacles, step, m_hulls);
    m_ride.hop = false;
    // The walker is carried along, so that everything that asks where the player is gets the answer.
    m_walker.place(m_bike.position(), m_bike.facing(), 0.0);
}

void ShipMode::stepOff() {
    const dvec3 up = glm::normalize(m_bike.position());
    const dvec3 left = glm::cross(up, m_bike.facing());
    // To the left, unless the fuselage is there: its boxes are hollow, and someone put inside could not get out.
    dvec3 spot = m_bike.position() + left * 1.6;
    const KinematicState ship = m_ship.surfaceState();
    const dvec3 local = glm::conjugate(ship.orientation) * (spot - ship.position);
    // The fuselage from nose to tail, widened by the walker's radius.
    if (std::abs(local.x) < 1.7 + flight::Walker::kRadius && local.z > -7.4 && local.z < 7.0)
        spot = m_bike.position() - left * 1.6;
    m_walker.place(spot, m_bike.facing(), 0.0);
    m_walk = {};
}

void ShipMode::setBikeOwned(bool owned) {
    if (!owned) {
        m_riding = m_bikePlaced = false;
        return;
    }
    if (m_bikePlaced || !m_ship.landed()) return; // it needs ground to be set down on
    // To the left of the ship, clear of its wing.
    const KinematicState ship = m_ship.surfaceState();
    const dvec3 ahead = ship.orientation * dvec3(0.0, 0.0, -1.0);
    m_bike.place(ship.position + ship.orientation * dvec3(-8.0, 0.0, 0.0), ahead);
    m_bikePlaced = true;
}

gameplay::BikeRecord ShipMode::bikeRecord() const {
    if (!m_bikePlaced) return {};
    return {true, m_bike.position(), m_bike.facing()};
}

void ShipMode::restoreBike(const gameplay::BikeRecord& r) {
    m_riding = false;
    m_bikePlaced = r.placed;
    if (!r.placed) return;
    m_bike.place(r.position, r.facing);
    // Saved in the saddle: stand beside it.
    const dvec3 apart = m_walker.feet() - m_bike.position();
    if (m_onFoot && glm::length(apart) < flight::Bike::kRideHeight + 1.0) stepOff();
}

dvec3 ShipMode::riderEye() const {
    const dvec3 at = m_bike.position(m_alpha);
    return at + glm::normalize(at) * 0.9;
}

bool ShipMode::canRide() const {
    return m_onFoot && !m_riding && m_bikePlaced &&
           glm::distance(m_walker.feet(), m_bike.position()) < kRideReach;
}

void ShipMode::rideCamera(f64 alpha) {
    const dvec3 at = m_bike.position(alpha);
    const dvec3 up = glm::normalize(at);
    const dvec3 forward = m_bike.facing();
    const f64 fast = m_bike.speed() / flight::Bike::kSpeed;
    dvec3 eye = at - forward * (5.5 + 2.0 * fast) + up * 2.0;
    const f64 floor = m_surface->desc().radius + m_surface->elevation(glm::normalize(eye), 1.0) + 0.6;
    if (glm::length(eye) < floor) eye = glm::normalize(eye) * floor;
    const dvec3 look = glm::normalize(at + forward * 8.0 + up * 0.4 - eye);
    const dvec3 right = glm::normalize(glm::cross(look, up));
    m_view.setCamera(eye, glm::quat_cast(glm::dmat3(right, glm::cross(right, look), -look)));
}

void ShipMode::replaceWreck() {
    // Someone on foot stays where they are; otherwise the new ship is parked near the wreck.
    const dvec3 where = m_onFoot ? m_walker.feet() : m_ship.surfaceState().position;
    const bool riding = m_riding;
    restore({}, where, m_onFoot);
    m_riding = riding && m_onFoot;
    m_wrecked = 0.0;
}

bool ShipMode::canTravel() const {
    const PlanetDesc& planet = m_surface->desc();
    return flying() && m_ship.upgrades.engineCore && !m_ship.destroyed() &&
           m_ship.telemetry().altitude > std::max(planet.atmosphereHeight, planet.maxElevation);
}

void ShipMode::arrive(f64 clearance, f64 hull) {
    m_docking.reset();
    m_ship.placeAbove(glm::normalize(m_view.position()), clearance);
    flight::ShipState state = m_ship.state();
    state.hull = hull;
    state.gearDown = false;
    m_ship.restore(state);
    (void)m_ship.takeEvents(); // being set down here is not something the player did
    m_ship.setPilot(true);
    m_input.reset();
    m_camera.reset();
    m_drawn = m_ship.interpolated(1.0);
    m_onFoot = false;
    m_riding = false;
    m_bikePlaced = false; // it comes along, and is set beside the ship once there is somewhere to stand
}

bool ShipMode::canBoard() const {
    return !m_riding && !m_ship.destroyed() &&
           glm::distance(m_walker.feet(), m_ship.hatchPosition()) < kBoardReach;
}

void ShipMode::update(const Input& input, Window* window, f64 delta, f64 alpha) {
    if (input.pressed("debug.free_camera")) {
        m_free = !m_free;
        m_camera.reset();
    }
    const bool capture = !m_free && (input.pressed("ship.capture_mouse") ||
                                     (m_captured && !input.pressed("ship.release_mouse")));
    if (capture != m_captured) {
        m_captured = capture;
        if (window) window->setMouseCaptured(capture);
    }
    if (m_free) {
        m_drawn = m_ship.interpolated(1.0);
        m_view.update(input, delta);
        return;
    }
    m_alpha = alpha;
    if (input.pressed("player.board")) {
        // Between the ship's hatch and the bike, the nearer one is meant.
        const bool bike = canRide() && (!canBoard() || glm::distance(m_walker.feet(), m_bike.position()) <
                                                           glm::distance(m_walker.feet(), m_ship.hatchPosition()));
        if (m_riding) {
            if (m_bike.speed() < kStepOffSpeed) {
                m_riding = false;
                stepOff();
            }
        } else if (bike) {
            m_riding = true;
            m_ride = {};
        } else if (!m_onFoot && m_ship.canDisembark()) {
            const KinematicState exit = m_ship.exitPoint();
            m_walker.place(exit.position, exit.orientation * dvec3(0, 0, -1));
            m_ship.setPilot(false);
            m_input.reset();
            m_walk = {};
            m_onFoot = true;
            m_boarding.push_back(gameplay::ShipEvent::Disembarked);
        } else if (m_onFoot && canBoard()) {
            m_ship.setPilot(true);
            m_camera.reset();
            m_onFoot = false;
            m_boarding.push_back(gameplay::ShipEvent::Boarded);
        }
    }
    m_drawn = m_ship.interpolated(alpha);
    if (m_riding) {
        m_ride.throttle = input.value("walk.forward");
        m_ride.steer = glm::clamp(f64{input.value("walk.right")} + f64{input.value("walk.turn")}, -1.0, 1.0);
        m_ride.hop |= input.pressed("walk.jump");
        rideCamera(alpha);
        m_view.updateCreatures(delta, m_bike.position(alpha), 3.0, false);
        return;
    }
    if (m_onFoot) {
        m_walk.forward = input.value("walk.forward");
        m_walk.right = input.value("walk.right");
        m_walk.run = input.down("walk.run");
        m_walk.jump |= input.pressed("walk.jump"); // kept until a step has seen it
        glm::dvec2 turn = glm::dvec2(-input.value("walk.turn"), -input.value("walk.tilt")) * (2.0 * delta);
        if (m_captured) turn -= glm::dvec2(input.value("look.x"), input.value("look.y")) * 0.0025;
        m_walker.turn(turn);
        m_view.setCamera(m_walker.eye(alpha), m_walker.orientation());
        m_view.updateCreatures(delta, m_walker.feet(), m_walk.run ? 2.0 : 1.0, true);
        return;
    }
    if (input.pressed("foot.use") && m_station) {
        const KinematicState ship = m_ship.surfaceState();
        if (m_docking) {
            m_docking.reset(); // cast off; the ship holds where it is until flown away
            m_input.reset();
        } else if (m_stationOpen && !m_ship.destroyed() &&
                   flight::canDock(*m_station, ship.position, glm::length(ship.velocity))) {
            m_docking = Docking{ship};
            m_input.reset();
        }
    }
    const flight::FlightButtons buttons = m_input.update(input, delta, m_captured);
    if (m_docking) m_input.reset(); // the throttle does not wind up against the clamps
    if (buttons.gear) m_ship.toggleGear();
    if (buttons.assist) m_ship.setAssist(!m_ship.assist());
    if (buttons.camera) m_camera.toggleView();
    const flight::CameraPose pose = m_camera.update(m_drawn, *m_surface, delta, m_input.look());
    m_view.setCamera(pose.position, pose.orientation);
    m_view.updateCreatures(delta, m_drawn.position, 3.0, false); // a ship is louder than a person
}

std::vector<gameplay::ShipEvent> ShipMode::takeEvents() {
    std::vector<gameplay::ShipEvent> events = std::exchange(m_boarding, {});
    for (const flight::ShipEvent& e : m_ship.takeEvents()) events.push_back(toGameplay(e.type));
    return events;
}

gameplay::ShipRecord ShipMode::record() const {
    gameplay::ShipRecord r;
    if (m_ship.destroyed()) return r; // a wreck is not saved: loading gives a new ship
    const flight::ShipState s = m_ship.state();
    r.position = s.position;
    r.velocity = s.velocity;
    r.orientation = s.orientation;
    r.angularVelocity = s.angularVelocity;
    r.throttle = s.throttle;
    r.gearDown = s.gearDown;
    r.assist = s.assist;
    r.landed = s.landed;
    r.hull = s.hull;
    r.placed = true;
    return r;
}

void ShipMode::restore(const gameplay::ShipRecord& r, const dvec3& player, bool onFoot) {
    if (r.placed) {
        m_ship.restore({r.position, r.velocity, r.orientation, r.angularVelocity, r.throttle, r.hull, r.gearDown,
                        r.landed, r.assist});
    } else {
        flight::ShipState fresh;
        fresh.position = player;
        m_ship.restore(fresh); // repairs a wreck before it is moved
        flight::parkNear(m_ship, *m_surface, player);
    }
    m_riding = false;
    m_docking.reset();
    m_input.setThrottle(m_ship.state().throttle);
    m_drawn = m_ship.interpolated(1.0);
    m_camera.reset();
    // Out in flight there is nowhere to stand.
    m_onFoot = onFoot && m_ship.landed();
    if (m_onFoot) m_walker.place(player, m_view.viewDirection(), m_view.pitch());
    m_ship.setPilot(!m_onFoot);
    m_walk = {};
    if (m_onFoot) m_input.reset();
}

void ShipMode::render(render::RenderScene& scene) const {
    if (m_bikePlaced)
        for (const BikePart& part : m_bikeParts) {
            render::MeshInstance i;
            i.mesh = part.mesh;
            i.material = part.material;
            i.position = m_bike.position(m_alpha);
            i.orientation = quat(m_bike.orientation());
            scene.instances.push_back(i);
        }
    // From the cockpit the plain hull would only block the view.
    if (flying() && m_camera.view == flight::View::Cockpit) return;
    // The coarsest level that stays within a few millimetres a metre of distance: about two pixels on screen.
    const f64 allowed = 0.002 * glm::distance(m_drawn.position, scene.camera.position);
    const auto draw = [&](const std::vector<Level>& levels) {
        if (levels.empty()) return;
        const Level* chosen = &levels.front();
        for (const Level& level : levels)
            if (level.error <= allowed) chosen = &level;
        for (const Part& part : chosen->parts) {
            render::MeshInstance i;
            i.mesh = part.mesh;
            i.material = part.material;
            i.position = m_drawn.position;
            i.orientation = quat(m_drawn.orientation);
            scene.instances.push_back(i);
        }
    };
    const auto other = m_looks.find(m_flown);
    const Look& look = other != m_looks.end() ? other->second : m_first;
    if (!m_standIn || !m_ship.gearDown()) draw(look.hull);
    if (m_ship.gearDown()) draw(look.gear);
}

ShipReadout ShipMode::readout() const {
    const flight::Telemetry& t = m_ship.telemetry();
    ShipReadout r;
    r.onFoot = m_onFoot;
    r.freeCamera = m_free;
    r.landed = m_ship.landed();
    r.destroyed = m_ship.destroyed();
    r.gearDown = m_ship.gearDown();
    r.assist = m_ship.assist();
    r.tooSteep = !m_onFoot && t.tooSteep && m_ship.assist() && !m_ship.landed();
    r.canGetOut = !m_onFoot && m_ship.canDisembark();
    r.canGetIn = m_onFoot && canBoard();
    r.docked = docked();
    if (m_station && flying() && !m_docking && !m_ship.destroyed() &&
        flight::canDock(*m_station, m_ship.surfaceState().position, t.speed)) {
        r.canDock = m_stationOpen;
        r.berthClosed = !m_stationOpen;
    }
    r.speed = t.speed;
    r.climb = t.verticalSpeed;
    r.clearance = t.groundClearance;
    r.altitude = t.altitude;
    r.throttle = m_input.controls().throttle;
    r.hull = m_ship.hull();
    r.position = m_ship.hatchPosition();
    r.riding = m_riding;
    r.canRide = canRide();
    r.hasBike = m_bikePlaced;
    r.canGetOffBike = m_riding && m_bike.speed() < kStepOffSpeed;
    r.bikeSpeed = m_bike.speed();
    r.bikePosition = m_bike.position();
    return r;
}

Heard ShipMode::heard(const dvec3& sun) const {
    Heard h;
    const PlanetDesc& planet = m_surface->desc();
    const dvec3 ears = m_view.position();
    const f64 height = glm::length(ears) - planet.radius;
    h.air = planet.atmosphereHeight > 0.0 ? glm::clamp(1.0 - height / planet.atmosphereHeight, 0.0, 1.0) : 0.0;
    h.vacuum = planet.atmosphereHeight <= 0.0;
    const dvec3 up = glm::normalize(ears);
    h.sun = glm::dot(sun, up);
    if (planet.atmosphereHeight > 0.0) {
        // Full near the ground or sea, gone 120 m above it.
        const f64 ground = std::max(m_surface->elevation(up, 8.0), planet.hasOcean ? planet.seaLevel : -1e9);
        const f64 near = glm::clamp((120.0 - (height - ground)) / 100.0, 0.0, 1.0);
        (planet.hasOcean ? h.life : h.barren) = near; // worlds with seas are the living ones
    }
    if (h.life > 0.0) {
        for (const ecosystem::Animal& a : m_view.creatures().ecosystem().animals()) {
            if (a.state == ecosystem::State::Hidden || a.state == ecosystem::State::Sleep) continue;
            const f64 away = glm::distance(a.position, ears);
            if (a.state == ecosystem::State::Stalk || a.state == ecosystem::State::Charge)
                h.hunter = std::max(h.hunter, glm::clamp(1.0 - away / 60.0, 0.0, 1.0));
            else if (m_view.creatures().ecosystem().bestiary().species[a.species].body == ecosystem::BodyPlan::Grazer)
                h.herd = std::max(h.herd, glm::clamp(1.0 - away / 150.0, 0.0, 1.0));
        }
    }
    if (m_free) return h; // only the wind and the place: the ship and walker are frozen
    h.onFoot = m_onFoot && !m_riding;
    if (m_riding) {
        h.riding = true;
        h.throttle = m_ride.throttle;
        h.speed = m_bike.speed();
        return h;
    }
    if (m_onFoot) {
        h.grounded = m_walker.grounded();
        h.running = m_walk.run;
        h.feet = m_walker.feet();
        return h;
    }
    h.engineOn = !m_ship.destroyed();
    h.piloting = true;
    h.landed = m_ship.landed();
    h.gearDown = m_ship.gearDown();
    h.hull = m_ship.hull();
    h.climb = m_ship.telemetry().verticalSpeed;
    h.ship = m_ship.surfaceState().position;
    h.throttle = m_input.controls().throttle;
    h.boost = m_input.controls().boost;
    h.speed = m_ship.telemetry().speed;
    return h;
}

void ShipMode::debugUi() const {
    ImGui::SetNextWindowPos({10, 420}, ImGuiCond_FirstUseEver);
    if (ImGui::Begin("Ship", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        const flight::Telemetry& t = m_ship.telemetry();
        ImGui::Text("%s%s", m_free ? "free camera (all frozen)" : m_onFoot ? "on foot" : m_ship.landed() ? "landed" : "flying",
                    m_ship.destroyed() ? " - destroyed, a replacement is coming" : "");
        if (m_riding) {
            ImGui::Text("riding at %.0f m/s", m_bike.speed());
            ImGui::TextUnformatted("W S: speed    A D: steer    Space: hop    B: get off when slow");
        } else if (m_onFoot) {
            ImGui::Text("ship %.0f m away", glm::distance(m_walker.feet(), m_ship.hatchPosition()));
            if (canBoard()) ImGui::TextUnformatted("B: get in");
            ImGui::Separator();
            ImGui::TextUnformatted("W A S D: walk    Shift: run    Space: jump");
            ImGui::TextUnformatted("click: look with the mouse (Esc frees it)    B: get in    F2: free camera");
        } else {
            ImGui::Text("speed %.0f m/s   climb %+.0f m/s", t.speed, t.verticalSpeed);
            ImGui::Text("above ground %.0f m   altitude %.0f m", t.groundClearance, t.altitude);
            ImGui::Text("throttle %.0f%%   limit %.0f m/s", m_input.controls().throttle * 100.0, t.speedLimit);
            ImGui::Text("gear %s   assist %s   hull %.0f%%", m_ship.gearDown() ? "down" : "up",
                        m_ship.assist() ? "on" : "off", m_ship.hull() * 100.0);
            if (m_ship.canDisembark()) ImGui::TextUnformatted("B: get out");
            if (t.tooSteep && m_ship.assist() && !m_ship.landed())
                ImGui::TextUnformatted("too steep to land here: move to flatter ground");
            ImGui::Separator();
            ImGui::TextUnformatted("Space / Left Ctrl: up, down    W S: throttle    X: stop");
            ImGui::TextUnformatted("click: steer with the mouse (Esc frees it)    Q E: roll    A D: strafe");
            ImGui::TextUnformatted("G: gear   Z: assist   C: view   Shift: boost   F2: free camera");
        }
    }
    ImGui::End();
}

} // namespace exo::game
