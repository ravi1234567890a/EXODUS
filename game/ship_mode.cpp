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
    std::unique_ptr<ShipMode> mode(new ShipMode(frames, planetFrames, view));

    if (const Status model = mode->loadShipModel(renderer, assetDirectory); !model) {
        LOG_WARN("ship", "drawn as a plain shape: {}", model.error());
        MaterialDef paint;
        paint.baseColor = vec3(0.55f, 0.57f, 0.6f);
        paint.metallic = 0.7f;
        paint.roughness = 0.45f;
        const render::MaterialHandle material = renderer.addMaterial(paint);
        auto hull = renderer.meshes().add(meshOf(flight::makeShipShape(false)));
        if (!hull) return Error{hull.error()};
        auto withGear = renderer.meshes().add(meshOf(flight::makeShipShape(true)));
        if (!withGear) return Error{withGear.error()};
        mode->m_hull = {{0.0f, {{*hull, material}}}};
        mode->m_gear = {{0.0f, {{*withGear, material}}}};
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

Status ShipMode::loadShipModel(render::Renderer& renderer, const std::string& assetDirectory) {
    auto model = loadModel(assetDirectory + "/models/ship.emodel");
    if (!model) return Error{model.error()};
    std::vector<render::MaterialHandle> materials;
    for (const std::string& name : model->materials) {
        auto material = loadModelMaterial(renderer, assetDirectory, name);
        if (!material) return Error{material.error()};
        materials.push_back(*material);
    }
    for (const ModelVariant& variant : model->variants) {
        std::vector<Level>& out = variant.name == "gear" ? m_gear : m_hull;
        for (const ModelLod& lod : variant.lods) {
            Level level{lod.error, {}};
            for (const ModelSubmesh& submesh : lod.submeshes) {
                auto mesh = renderer.meshes().add(submeshData(lod, submesh));
                if (!mesh) return Error{mesh.error()};
                level.parts.push_back({*mesh, materials.at(submesh.material)});
            }
            out.push_back(std::move(level));
        }
    }
    return Ok{};
}

void ShipMode::fixedUpdate(f64 step) {
    if (m_free) return;
    m_time += step;
    m_planetFrames.setTime(m_frames, m_surface->desc(), m_time);
    m_ship.step(m_onFoot ? flight::ShipControls{} : m_input.controls(), step);
    if (m_onFoot) stepWalker(step);
    m_wrecked = m_ship.destroyed() ? m_wrecked + step : 0.0;
    if (m_wrecked > kWreckSeconds) replaceWreck();
}

void ShipMode::stepWalker(f64 step) {
    m_solids.clear();
    m_view.solidsNear(m_walker.feet(), 8.0, m_solids);
    m_obstacles.clear();
    for (const scatter::Solid& s : m_solids) m_obstacles.push_back({s.base, s.radius, s.height});
    const KinematicState ship = m_ship.surfaceState();
    for (const f64 along : kHull) {
        const dvec3 middle = ship.position + ship.orientation * dvec3(0.0, 0.0, along);
        const dvec3 up = glm::normalize(middle);
        m_obstacles.push_back({middle - up * 1.2, 1.2, 2.6}); // belly to back
    }
    m_walker.step(m_walk, m_obstacles, step, m_hulls);
    m_walk.jump = false;
}

void ShipMode::replaceWreck() {
    // Someone on foot stays where they are; otherwise the new ship is parked near the wreck.
    const dvec3 where = m_onFoot ? m_walker.feet() : m_ship.surfaceState().position;
    restore({}, where, m_onFoot);
    m_wrecked = 0.0;
}

bool ShipMode::canBoard() const {
    return !m_ship.destroyed() &&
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
        if (!m_onFoot && m_ship.canDisembark()) {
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
    const flight::FlightButtons buttons = m_input.update(input, delta, m_captured);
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
    // The stand-in with gear includes its hull.
    const bool standIn = m_gear.size() == 1 && m_hull.size() == 1;
    if (!standIn || !m_ship.gearDown()) draw(m_hull);
    if (m_ship.gearDown()) draw(m_gear);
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
    r.speed = t.speed;
    r.climb = t.verticalSpeed;
    r.clearance = t.groundClearance;
    r.altitude = t.altitude;
    r.throttle = m_input.controls().throttle;
    r.hull = m_ship.hull();
    r.position = m_ship.hatchPosition();
    return r;
}

Heard ShipMode::heard() const {
    Heard h;
    const PlanetDesc& planet = m_surface->desc();
    const dvec3 ears = m_view.position();
    const f64 height = glm::length(ears) - planet.radius;
    h.air = planet.atmosphereHeight > 0.0 ? glm::clamp(1.0 - height / planet.atmosphereHeight, 0.0, 1.0) : 0.0;
    if (m_free) return h; // only the wind: the ship and walker are frozen
    h.onFoot = m_onFoot;
    if (m_onFoot) {
        h.grounded = m_walker.grounded();
        h.running = m_walk.run;
        h.feet = m_walker.feet();
        return h;
    }
    h.engineOn = !m_ship.destroyed();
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
        if (m_onFoot) {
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
