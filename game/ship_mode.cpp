#include "ship_mode.h"

#include "flight/ship_shape.h"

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

} // namespace

Result<std::unique_ptr<ShipMode>> ShipMode::create(render::Renderer& renderer, FrameTree& frames,
                                                   flight::PlanetFrames planetFrames, PlanetView& view, Input& input,
                                                   const Config& settings) {
    std::unique_ptr<ShipMode> mode(new ShipMode(frames, planetFrames, view));

    auto hull = renderer.meshes().add(meshOf(flight::makeShipShape(false)));
    if (!hull) return Error{hull.error()};
    auto withGear = renderer.meshes().add(meshOf(flight::makeShipShape(true)));
    if (!withGear) return Error{withGear.error()};
    mode->m_hull = *hull;
    mode->m_hullWithGear = *withGear;
    MaterialDef paint;
    paint.baseColor = vec3(0.55f, 0.57f, 0.6f);
    paint.metallic = 0.7f;
    paint.roughness = 0.45f;
    mode->m_paint = renderer.addMaterial(paint);

    flight::FlightInput::bind(input, settings);
    Config defaults;
    defaults.set("bindings.debug.free_camera", "key:F2, pad:4");
    defaults.set("bindings.ship.capture_mouse", "mouse:1");
    defaults.set("bindings.ship.release_mouse", "key:Escape");
    input.loadBindings(defaults);
    input.loadBindings(settings);

    // Until the missions are in the game there is no way to earn the engine core, so it starts fitted.
    mode->m_ship.upgrades.engineCore = settings.getBool("game.engine_core", true);
    flight::parkNear(mode->m_ship, *mode->m_surface, view.position());
    mode->m_drawn = mode->m_ship.interpolated(1.0);
    return mode;
}

void ShipMode::fixedUpdate(f64 step) {
    if (!m_flying) return;
    m_time += step;
    m_planetFrames.setTime(m_frames, m_surface->desc(), m_time);
    m_ship.step(m_input.controls(), step);
}

void ShipMode::update(const Input& input, Window* window, f64 delta, f64 alpha) {
    if (input.pressed("debug.free_camera")) {
        m_flying = !m_flying;
        m_camera.reset();
    }
    const bool capture = m_flying && (input.pressed("ship.capture_mouse") || (m_captured && !input.pressed("ship.release_mouse")));
    if (capture != m_captured) {
        m_captured = capture;
        if (window) window->setMouseCaptured(capture);
    }
    if (!m_flying) {
        m_drawn = m_ship.interpolated(1.0);
        m_view.update(input, delta);
        return;
    }
    const flight::FlightButtons buttons = m_input.update(input, delta, m_captured);
    if (buttons.gear) m_ship.toggleGear();
    if (buttons.assist) m_ship.setAssist(!m_ship.assist());
    if (buttons.camera) m_camera.toggleView();
    m_drawn = m_ship.interpolated(alpha);
    const flight::CameraPose pose = m_camera.update(m_drawn, *m_surface, delta, m_input.look());
    m_view.setCamera(pose.position, pose.orientation);
    m_view.updateCreatures(delta, m_drawn.position, 3.0, false); // a ship is louder than a person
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

void ShipMode::restore(const gameplay::ShipRecord& r, const dvec3& near) {
    if (r.placed) {
        m_ship.restore({r.position, r.velocity, r.orientation, r.angularVelocity, r.throttle, r.hull, r.gearDown,
                        r.landed, r.assist});
    } else {
        flight::ShipState fresh;
        m_ship.restore(fresh); // repairs a wreck before it is moved
        flight::parkNear(m_ship, *m_surface, near);
    }
    m_input.setThrottle(m_ship.state().throttle);
    m_drawn = m_ship.interpolated(1.0);
    m_camera.reset();
}

void ShipMode::render(render::RenderScene& scene) const {
    // From the cockpit the plain hull would only block the view.
    if (m_flying && m_camera.view == flight::View::Cockpit) return;
    render::MeshInstance ship;
    ship.mesh = m_ship.gearDown() ? m_hullWithGear : m_hull;
    ship.material = m_paint;
    ship.position = m_drawn.position;
    ship.orientation = quat(m_drawn.orientation);
    scene.instances.push_back(ship);
}

void ShipMode::debugUi() const {
    ImGui::SetNextWindowPos({10, 420}, ImGuiCond_FirstUseEver);
    if (ImGui::Begin("Ship", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        const flight::Telemetry& t = m_ship.telemetry();
        ImGui::Text("%s%s", !m_flying ? "free camera (ship frozen)" : m_ship.landed() ? "landed" : "flying",
                    m_ship.destroyed() ? " - destroyed" : "");
        ImGui::Text("speed %.0f m/s   climb %+.0f m/s", t.speed, t.verticalSpeed);
        ImGui::Text("above ground %.0f m   altitude %.0f m", t.groundClearance, t.altitude);
        ImGui::Text("throttle %.0f%%   limit %.0f m/s", m_input.controls().throttle * 100.0, t.speedLimit);
        ImGui::Text("gear %s   assist %s   hull %.0f%%", m_ship.gearDown() ? "down" : "up",
                    m_ship.assist() ? "on" : "off", m_ship.hull() * 100.0);
        ImGui::Separator();
        ImGui::TextUnformatted("Space / Left Ctrl: up, down    W S: throttle    X: stop");
        ImGui::TextUnformatted("click: steer with the mouse (Esc frees it)    Q E: roll    A D: strafe");
        ImGui::TextUnformatted("G: gear   Z: assist   C: view   Shift: boost   F2: free camera");
    }
    ImGui::End();
}

} // namespace exo::game
