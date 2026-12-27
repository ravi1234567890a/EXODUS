#include "voyage.h"

#include "core/log.h"

#include <glm/gtc/quaternion.hpp>

namespace exo::game {

Result<std::unique_ptr<Voyage>> Voyage::create(BodyWorldContext context, PlanetViewSettings view,
                                               gameplay::Content content) {
    Config defaults;
    defaults.set("bindings.ship.travel", "key:J, pad:11");
    defaults.set("bindings.ship.destination", "key:N, pad:12");
    context.input.loadBindings(defaults);
    context.input.loadBindings(context.settings);

    std::unique_ptr<Voyage> voyage(new Voyage(std::move(context)));
    const BodyWorldContext& c = voyage->m_context;
    voyage->m_home = std::move(view);
    voyage->m_content = std::move(content);
    auto world = BodyWorld::create(c, voyage->m_home, voyage->m_content);
    if (!world) return Error{world.error()};
    voyage->m_world = std::move(*world);
    auto sky = SkyView::create(c.renderer, voyage->m_world->planet().surface().desc(), voyage->m_home.seed,
                               glm::normalize(voyage->m_world->planet().position()), c.settings);
    if (!sky) return Error{sky.error()};
    voyage->m_sky = std::move(*sky);
    voyage->m_drive = std::make_unique<universe::TravelDrive>(voyage->system());
    voyage->m_body = voyage->system().home;

    const bool onMoon = c.settings.getBool("debug.start_on_moon", false);
    const bool onDesert = c.settings.getBool("debug.start_on_desert", false);
    if (onMoon || onDesert || c.settings.getBool("debug.start_on_ice", false)) {
        const std::optional<u32> there = onMoon     ? voyage->destination()
                                         : onDesert ? voyage->neighbour()
                                                    : voyage->system().iceMoon;
        if (!there) return Error{"there is no such world to start on"};
        voyage->m_carried = voyage->m_world->play().session().rules().state();
        voyage->m_world.reset(); // two worlds do not fit in the renderer
        if (const Status built = voyage->build(*there); !built) return Error{built.error()};
    }
    voyage->m_world->planet().setSun(voyage->m_sky->sunDirection());
    return voyage;
}

std::optional<u32> Voyage::neighbour() const {
    const universe::StarSystem& s = system();
    for (u32 i = s.home + 1; i < s.bodies.size(); ++i)
        if (s.bodies[i].parent < 0 && s.bodies[i].landable) return i;
    return std::nullopt;
}

std::vector<u32> Voyage::destinations() const {
    const universe::StarSystem& s = system();
    std::vector<u32> all{s.home};
    for (u32 i = 0; i < s.bodies.size(); ++i)
        if (s.bodies[i].parent == static_cast<i32>(s.home)) all.push_back(i);
    if (const auto planet = neighbour()) all.push_back(*planet);
    if (s.iceMoon) all.push_back(*s.iceMoon);
    std::erase(all, m_body);
    return all;
}

std::optional<u32> Voyage::destination() const {
    const std::vector<u32> all = destinations();
    if (all.empty()) return std::nullopt;
    return all[m_choice % all.size()];
}

std::string Voyage::shownName(u32 body) const {
    return body == system().home ? "the home planet" : system().bodies[body].name;
}

std::string Voyage::nameOf(u32 body) const {
    return body == system().home ? std::string() : system().bodies[body].name;
}

Status Voyage::build(u32 body) {
    m_sky->setBody(body);
    PlanetViewSettings view = m_home;
    if (body != system().home) {
        const universe::Body& there = system().bodies[body];
        const bool ice = body == system().iceMoon;
        if (ice)
            view.ice = there.desc;
        else if (there.kind == universe::BodyKind::Moon)
            view.airless = there.desc;
        else
            view.desert = there.desc;
        view.sites.clear();
        // Down on the day side, with the sun well up and to one side, so that the ground shows its shape.
        dvec3 sun = m_sky->sunDirection();
        view.startUp = glm::normalize(sun + 1.2 * tangentFrame(sun).east);
        if (ice) {
            view.sunlight = system().sunlight(body, m_sky->time());
            // The moon turns one face to its giant, so the sun goes round behind it once a day. Arrive when the two are
            // well apart: the giant is then in the sky by daylight, and not across the sun.
            const u32 planet = system().planetOf(body);
            const f64 day = system().bodies[body].orbit.period;
            const auto apart = [&](f64 time) {
                return glm::dot(glm::normalize(system().seenFrom(body, planet, time)), system().sunDirection(body, time));
            };
            for (int step = 0; step < 200 && std::abs(apart(m_sky->time()) - 0.25) > 0.15; ++step)
                m_sky->setTime(m_sky->time() + day / 200.0);
            sun = m_sky->sunDirection();
            // The sun comes first. Of the places with it well up, take the one where the giant hangs nearest to 20
            // degrees over the horizon; when the two are on opposite sides of the sky it is out of sight.
            const dvec3 giant = glm::normalize(system().seenFrom(body, system().planetOf(body), m_sky->time()));
            const TangentFrame around = tangentFrame(sun);
            f64 best = -10.0;
            for (int step = 0; step < 72; ++step) {
                f64 s = 0.0, c = 0.0;
                universe::sinCos(step * universe::kTwoPi / 72.0, s, c);
                const dvec3 up = glm::normalize(sun + 1.1 * (around.east * c + around.north * s)); // sun at 42 degrees
                const f64 score = -std::abs(glm::dot(up, giant) - 0.34);
                if (score > best) {
                    best = score;
                    view.startUp = up;
                }
            }
        }
    }
    auto world = BodyWorld::create(m_context, view, m_content);
    if (!world) return Error{world.error()};
    m_world = std::move(*world);
    m_body = body;
    m_choice = 0;

    gameplay::GameState state = m_carried;
    state.body = nameOf(body);
    // Where things were left belongs to the ground they were left on.
    state.ship = {};
    state.bike = {};
    state.player = {};
    state.player.position = m_world->planet().position();
    m_world->play().session().adopt(std::move(state));
    m_context.hud.newSession();
    m_world->ship().setEngineCore(m_carried.upgrades.contains("engine_core"));
    m_world->planet().setSun(m_sky->sunDirection());
    return Ok{};
}

void Voyage::depart(u32 to) {
    if (!m_world || to == m_body) return;
    m_carried = m_world->play().session().rules().state();
    m_hull = m_world->ship().hull();
    m_drive->start(m_body, to, m_world->ship().shipPosition(), m_sky->time());
    m_to = to;
    m_travelling = true;
}

void Voyage::fixedUpdate(f64 step) {
    if (m_world && !m_travelling) m_world->ship().fixedUpdate(step);
}

void Voyage::update(Input& input, Window* window, f64 delta, f64 alpha) {
    if (m_travelling) {
        m_sky->update(delta, dvec3(0.0, 1.0, 0.0));
        m_drive->step(delta, m_sky->time());
        return;
    }
    if (!m_world) return;
    PlanetView& planet = m_world->planet();
    ShipMode& ship = m_world->ship();
    PlayView& play = m_world->play();
    m_sky->update(delta, glm::normalize(planet.position()));
    planet.setSun(m_sky->sunDirection());
    ship.update(input, window, delta, alpha);
    play.setSkyTime(m_sky->time());
    play.update(input, delta, ship);
    if (const auto time = play.takeLoadedSkyTime()) m_sky->setTime(*time);
    if (const auto name = play.takeLoadElsewhere()) {
        for (u32 i = 0; i < system().bodies.size(); ++i)
            if (nameOf(i) == *name) m_loadAt = i;
        if (!m_loadAt) play.session().post("Could not load: the save is from an unknown world");
    }
    if (input.pressed("ship.destination") && ship.flying()) {
        chooseNext();
        if (const std::optional<u32> to = destination())
            play.session().post("Travel drive set for " + shownName(*to) + " (J to go)");
    }
    if (input.pressed("ship.travel") && ship.flying()) {
        const std::optional<u32> to = destination();
        if (to && ship.canTravel())
            depart(*to);
        else
            play.session().post("The travel drive needs the engine core, and open space above the air");
    }
}

Status Voyage::render(render::RenderScene& scene, u32 viewportHeight, f64 delta) {
    if (m_loadAt) {
        const u32 at = *std::exchange(m_loadAt, std::nullopt);
        m_carried = m_world->play().session().rules().state(); // what is kept if the load fails
        m_world.reset();
        if (const Status built = build(at); !built) return built;
        m_world->play().requestLoad();
    }
    if (m_travelling && m_drive->state().arrived) {
        m_travelling = false;
        if (const Status built = build(m_to); !built) return built;
        m_world->ship().arrive(kArrivalClearance, m_hull);
        m_world->play().session().post(m_to == system().home ? "Arrived home"
                                                             : "Arrived at " + system().bodies[m_to].name);
    }
    if (m_travelling) {
        m_world.reset();
        const f64 time = m_sky->time();
        const u32 reference = m_drive->state().reference;
        const dvec3 at = m_drive->position(time);
        // Looking where the player is going, not where the drive is steering as it rounds the body left behind.
        const dvec3 there = m_to == reference ? dvec3(0.0) : system().seenFrom(reference, m_to, time);
        const dvec3 forward = glm::normalize(there - at);
        const TangentFrame around = tangentFrame(forward); // any two directions square to the way ahead
        m_sky->setBody(reference);
        scene.camera.frame = m_context.planetFrames.surface;
        scene.camera.position = at;
        scene.camera.orientation = glm::quat_cast(glm::dmat3(around.east, glm::cross(around.east, forward), -forward));
        scene.camera.verticalFov = glm::radians(static_cast<f32>(m_fieldOfView));
        scene.atmosphere.enabled = false;
        scene.ambientLuminance = vec3(300.0f);
        scene.exposureEv100 = 14.0f;
        m_sky->renderFromSpace(scene, viewportHeight);
        return Ok{};
    }
    if (!m_world) return Ok{};
    m_world->planet().render(scene, viewportHeight, delta);
    scene.camera.verticalFov = glm::radians(static_cast<f32>(m_fieldOfView));
    m_sky->render(scene, viewportHeight);
    // The models are placed for the camera where the game put it; the little the feel adds does not move them.
    m_world->ship().render(scene);
    m_world->play().render(scene, viewportHeight);
    m_feel.apply(scene.camera, m_world->ship().heard(sunDirection()), glm::normalize(m_world->planet().position()),
                 delta, m_cameraMotion);
    const ShipReadout seat = m_world->ship().readout();
    if (seat.onFoot && !seat.riding && !seat.freeCamera && !m_handsHidden)
        m_world->play().renderHands(scene, viewportHeight, delta);
    return Ok{};
}

void Voyage::drawHud(f64 delta) {
    if (m_travelling) {
        m_context.hud.drawTravel(shownName(m_to), m_drive->remaining(m_sky->time()));
    } else if (m_world) {
        m_world->play().drawHud(m_world->ship(), delta);
    }
}

} // namespace exo::game
