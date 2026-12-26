// EXODUS. A planet to fly over, from orbit to the ground. "--scene materials" shows the renderer's test scene instead.
#include "app/application.h"
#include "audio/output.h"
#include "body_world.h"
#include "core/file.h"
#include "sky_view.h"
#include "story_sites.h"

#include <filesystem>
#include <glm/gtc/constants.hpp>
#include <imgui.h>

using namespace exo;

namespace {

struct Placement {
    dvec3 position{0.0};
};
struct Visual {
    render::MeshHandle mesh;
    render::MaterialHandle material;
};

class Game final : public Application {
public:
    Game() : Application("EXODUS") {}

private:
    Status onStart() override {
        for (const auto& [action, keys] : std::initializer_list<std::pair<const char*, const char*>>{
                 {"fly.forward", "key:W, key:S*-1, axis:1*-1"}, {"fly.right", "key:D, key:A*-1, axis:0"},
                 {"fly.up", "key:E, key:Q*-1"}, {"fly.fast", "key:Left Shift"}, {"look.enable", "mouse:3"},
                 {"look.x", "mouse_x"}, {"look.y", "mouse_y"}, {"stick.x", "axis:2"}, {"stick.y", "axis:3"}}) {
            Config defaults;
            defaults.set(std::string("bindings.") + action, keys);
            input.loadBindings(defaults);
        }
        input.loadBindings(settings); // the player's own bindings win

        if (options.scene.empty()) {
            // The mission files say what the planet has to make room for.
            auto content = gameplay::Content::load(dataDirectory());
            if (!content) return Error{content.error()};
            m_content = std::move(*content);
            m_view = {.seed = static_cast<u64>(settings.getInt("game.seed", 7)),
                      .startAltitude = settings.getFloat("game.start_altitude", 3000.0),
                      .pixelError = settings.getFloat("graphics.terrain_pixel_error", 1.5),
                      .sceneryInstances = static_cast<u32>(settings.getInt("graphics.scenery_instances", 20000)),
                      .sceneryTriangles = static_cast<u64>(settings.getInt("graphics.scenery_triangles", 6000000)),
                      .sites = game::siteRequests(m_content)};
            m_hud.loadFonts(assetDirectory() + "/fonts");
            // The planet's inertial frame and the surface that turns with it. The scene is built in the latter.
            const FrameId inertial = frames.create({});
            m_planetFrames = {inertial, frames.create(inertial)};
            if (const Status world = buildWorld(); !world) return Error{world.error()};
            auto sky = game::SkyView::create(*renderer, m_world->planet().surface().desc(), m_view.seed,
                                             glm::normalize(m_world->planet().position()), settings);
            if (!sky) return Error{sky.error()};
            m_sky = std::move(*sky);
            // For looking at the moon until the travel drive takes the player there.
            if (settings.getBool("debug.start_on_moon", false))
                if (const Status moved = goToMoon(); !moved) return Error{moved.error()};
            m_world->planet().setSun(m_sky->sunDirection());
            if (!options.headless) startSound();
            return Ok{};
        }
        if (options.scene != "materials") return Error{"unknown scene " + options.scene};

        // The scene sits 1 AU from its frame's origin, where 32-bit positions would be 16 km apart: if anything
        // skipped the camera-relative conversion, it would be obvious.
        m_frame = frames.create({});
        m_origin = dvec3(1.495978707e11, 0.0, 0.0);
        m_position = m_origin + dvec3(0.0, 1.2, 13.0);

        auto sphere = renderer->meshes().add(render::makeSphere(0.8f, 48, 96));
        if (!sphere) return Error{sphere.error()};
        for (int metal = 0; metal < 2; ++metal)
            for (int i = 0; i < 7; ++i) {
                MaterialDef m;
                m.baseColor = metal ? vec3(1.0f, 0.71f, 0.29f) : vec3(0.5f, 0.08f, 0.05f); // gold; red dielectric
                m.metallic = static_cast<f32>(metal);
                m.roughness = 0.05f + 0.95f * static_cast<f32>(i) / 6.0f;
                const Entity e = registry.create();
                registry.add<Placement>(e, {m_origin + dvec3((i - 3) * 2.0, metal ? 2.2 : 0.2, 0.0)});
                registry.add<Visual>(e, {*sphere, renderer->addMaterial(m)});
            }

        return Ok{};
    }

    Status buildWorld() {
        auto world = game::BodyWorld::create({.renderer = *renderer,
                                              .jobs = *jobs,
                                              .frames = frames,
                                              .planetFrames = m_planetFrames,
                                              .input = input,
                                              .settings = settings,
                                              .hud = m_hud,
                                              .assetDirectory = assetDirectory(),
                                              .savePath = userDataDirectory() + "/saves/slot1.sav"},
                                             m_view, m_content);
        if (!world) return Error{world.error()};
        m_world = std::move(*world);
        return Ok{};
    }

    Status goToMoon() {
        const universe::StarSystem& system = m_sky->system();
        for (u32 i = 0; i < system.bodies.size(); ++i) {
            if (system.bodies[i].parent != static_cast<i32>(system.home)) continue;
            m_world.reset(); // two worlds do not fit in the renderer
            m_view.airless = system.bodies[i].desc;
            m_view.sites.clear();
            m_sky->setBody(i);
            // Down on the day side, with the sun well up and to one side, so that craters cast shadows.
            const dvec3 sun = m_sky->sunDirection();
            m_view.startUp = glm::normalize(sun + 1.2 * tangentFrame(sun).east);
            return buildWorld();
        }
        return Error{"the home planet has no moon"};
    }

    // The game is playable without sound, so a machine without a sound device only warns.
    void startSound() {
        m_sound.load(assetDirectory());
        m_sound.mixer().setVolume(static_cast<f32>(settings.getFloat("audio.volume", 0.8)));
        auto output = audio::AudioOutput::open(m_sound.mixer());
        if (!output) return LOG_WARN("sound", "no sound: {}", output.error());
        m_audio = std::move(*output);
        LOG_INFO("sound", "playing on the default device");
    }

    void updateSound(f64 delta) {
        gameplay::Session& session = m_world->play().session();
        game::Heard heard = m_world->ship().heard();
        heard.scanning = session.scanProgress() > 0.0;
        m_sound.update(heard, delta);
        for (const gameplay::Notice::Type type : session.takeHeard()) {
            if (type == gameplay::Notice::Type::Discovery) m_sound.scanned();
            if (type == gameplay::Notice::Type::ItemGained) m_sound.collected();
        }
    }

    void onStop() override {
        m_audio.reset();
        // tests/CMakeLists.txt fails planet_smoke on this message: a run that never draws the planet proves nothing.
        if (m_world && m_world->planet().patchesDrawn() == 0) LOG_ERROR("app", "the planet drew no patches");
        m_sky.reset();
        m_world.reset();
    }

    void onFixedUpdate(f64 step) override {
        if (m_world) m_world->ship().fixedUpdate(step);
    }

    // Mission files beside the program, where players can change them, else the source tree's.
    static std::string dataDirectory() {
        const std::string beside = executableDirectory() + "/data";
        return std::filesystem::exists(beside) ? beside : EXODUS_SOURCE_DATA;
    }

    // The source tree's assets when the program runs where it was built, else the copy beside the program.
    static std::string assetDirectory() {
        if (std::filesystem::exists(EXODUS_SOURCE_ASSETS "/terrain")) return EXODUS_SOURCE_ASSETS;
        return executableDirectory() + "/assets";
    }

    void onDebugUi() override {
        if (!m_world) return;
        game::PlanetView& planet = m_world->planet();
        m_world->play().drawUi();
        if (ImGui::Begin("Planet")) {
            const auto s = planet.stats();
            ImGui::Text("altitude %.0f m", planet.altitude());
            ImGui::Text("patches: %u drawn, %u resident (%zu MB), %u refused", planet.patchesDrawn(), s.resident,
                        s.residentBytes >> 20, s.refused);
            ImGui::Text("scenery: %zu objects", planet.objectsDrawn());
            if (m_world->ship().freeCamera())
                ImGui::TextUnformatted("W A S D: move, Q E: down and up, Shift: faster, right mouse: look");
        }
        ImGui::End();
        m_world->ship().debugUi();
    }

    void onHud() override {
        if (m_world) m_world->play().drawHud(m_world->ship(), m_delta);
    }

    void onUpdate(f64 delta, f64 alpha) override {
        m_delta = delta;
        const bool look = input.down("look.enable");
        if (m_world) {
            game::PlanetView& planet = m_world->planet();
            game::ShipMode& ship = m_world->ship();
            // The ship and walker capture the mouse themselves; with the free camera, the right button looks around.
            const bool looking = look && ship.freeCamera();
            if (window && looking != m_looking) window->setMouseCaptured(m_looking = looking);
            m_sky->update(delta, glm::normalize(planet.position()));
            planet.setSun(m_sky->sunDirection());
            ship.update(input, window.get(), delta, alpha);
            game::PlayView& play = m_world->play();
            play.setSkyTime(m_sky->time());
            play.update(input, delta, ship);
            if (const auto time = play.takeLoadedSkyTime()) m_sky->setTime(*time);
            return updateSound(delta);
        }
        if (window && look != m_looking) window->setMouseCaptured(m_looking = look);
        if (look) {
            m_yaw -= input.value("look.x") * 0.0025;
            m_pitch -= input.value("look.y") * 0.0025;
        }
        m_yaw -= input.value("stick.x") * 2.0 * delta;
        m_pitch = glm::clamp(m_pitch - input.value("stick.y") * 2.0 * delta, -1.5, 1.5);
        const dvec3 move(input.value("fly.right"), input.value("fly.up"), -input.value("fly.forward"));
        m_position += orientation() * move * (input.down("fly.fast") ? 40.0 : 6.0) * delta;
    }

    void onRender(render::RenderScene& scene) override {
        if (m_world) {
            m_world->planet().render(scene, viewportSize().y, m_delta);
            m_sky->render(scene, viewportSize().y);
            m_world->ship().render(scene);
            return m_world->play().render(scene, viewportSize().y);
        }
        if (options.scene.empty()) return; // the planet failed to start, and the program is about to exit
        scene.camera.frame = m_frame;
        scene.camera.position = m_position;
        scene.camera.orientation = orientation();
        scene.camera.verticalFov = glm::radians(50.0f);
        scene.sunDirection = glm::normalize(vec3(0.5f, 0.6f, 0.7f));
        scene.ambientLuminance = vec3(2500.0f, 3000.0f, 4000.0f);
        registry.each<Placement, Visual>([&](Entity e, Placement& p, Visual& v) {
            render::MeshInstance i;
            i.mesh = v.mesh;
            i.material = v.material;
            i.position = p.position;
            i.entity = e.index;
            scene.instances.push_back(i);
        });
        for (int i = -10; i <= 10; ++i) {
            const vec4 grey(0.12f, 0.12f, 0.12f, 1.0f);
            scene.debugLine(m_origin + dvec3(i, -1, -10), m_origin + dvec3(i, -1, 10), grey);
            scene.debugLine(m_origin + dvec3(-10, -1, i), m_origin + dvec3(10, -1, i), grey);
        }
    }

    [[nodiscard]] dquat orientation() const {
        return glm::angleAxis(m_yaw, dvec3(0, 1, 0)) * glm::angleAxis(m_pitch, dvec3(1, 0, 0));
    }

    // What the world is built from. The content and settings are kept: travel builds it again.
    gameplay::Content m_content;
    game::PlanetViewSettings m_view;
    flight::PlanetFrames m_planetFrames;
    game::Hud m_hud;
    std::unique_ptr<game::BodyWorld> m_world;
    std::unique_ptr<game::SkyView> m_sky;
    game::Soundscape m_sound;
    std::unique_ptr<audio::AudioOutput> m_audio; // reads m_sound's mixer, so it goes first
    f64 m_delta = 0.0;
    FrameId m_frame;
    dvec3 m_origin{0.0}, m_position{0.0};
    f64 m_yaw = 0.0, m_pitch = 0.0;
    bool m_looking = false;
};

} // namespace

int main(int argc, char** argv) {
    Game game;
    return game.run(argc, argv);
}
