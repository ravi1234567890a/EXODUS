// EXODUS. A planet to fly over, from orbit to the ground. "--scene materials" shows the renderer's test scene instead.
#include "app/application.h"
#include "audio/output.h"
#include "core/file.h"
#include "story_sites.h"
#include "voyage.h"

#include <filesystem>
#include <glm/gtc/constants.hpp>
#include <imgui.h>
#include <map>
#include <optional>
#include <tuple>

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
        for (const auto& [action, keys] : std::initializer_list<std::pair<const char*, const char*>>{
                 {"ui.menu", "key:Escape, pad:6"}, {"ui.up", "key:Up, key:W, pad:11"},
                 {"ui.down", "key:Down, key:S, pad:12"}, {"ui.accept", "key:Return, key:Space, pad:0"},
                 {"ui.click", "mouse:1"}, {"ui.left", "key:Left, key:A, pad:13"},
                 {"ui.right", "key:Right, key:D, pad:14"}}) {
            Config defaults;
            defaults.set(std::string("bindings.") + action, keys);
            input.loadBindings(defaults);
        }
        input.loadBindings(settings); // the player's own bindings win

        if (options.scene.empty()) {
            // The mission files say what the planet has to make room for.
            auto content = gameplay::Content::load(dataDirectory());
            if (!content) return Error{content.error()};
            const game::PlanetViewSettings view{
                .seed = static_cast<u64>(settings.getInt("game.seed", 7)),
                .startAltitude = settings.getFloat("game.start_altitude", 3000.0),
                .pixelError = settings.getFloat("graphics.terrain_pixel_error", 1.5),
                .sceneryInstances = static_cast<u32>(settings.getInt("graphics.scenery_instances", 40000)),
                .sceneryTriangles = static_cast<u64>(settings.getInt("graphics.scenery_triangles", 6000000)),
                .sites = game::siteRequests(*content)};
            m_hud.loadFonts(assetDirectory() + "/fonts");
            auto places = place::loadPlaces(assetDirectory() + "/places/places.ini");
            if (!places) return Error{places.error()};
            // The inertial frame of the body underfoot and the surface that turns with it. The scene is built in the
            // latter.
            const FrameId inertial = frames.create({});
            m_radioLines = content->radio;
            auto voyage = game::Voyage::create({.renderer = *renderer,
                                                .jobs = *jobs,
                                                .frames = frames,
                                                .planetFrames = {inertial, frames.create(inertial)},
                                                .input = input,
                                                .settings = settings,
                                                .hud = m_hud,
                                                .assetDirectory = assetDirectory(),
                                                .savePath = userDataDirectory() + "/saves/slot1.sav",
                                                .places = std::move(*places)},
                                               view, std::move(*content));
            if (!voyage) return Error{voyage.error()};
            m_voyage = std::move(*voyage);
            m_savePath = userDataDirectory() + "/saves/slot1.sav";
            m_menu.options.read(settings); // settings.ini first, then what was set in the menu
            if (auto chosen = Config::load(userDataDirectory() + "/options.ini")) m_menu.options.read(*chosen);
            applyOptions();
            if (!options.headless) startSound();
            // A title screen for a person at the keyboard. A run of a set number of frames (tests, benchmarks) goes
            // straight into the game and never writes over the save.
            if (!options.headless && options.frames == 0) {
                m_interactive = true;
                m_menu.openTitle(std::filesystem::exists(m_savePath));
                m_sound.mixer().setVolume(static_cast<f32>(m_menu.options.volume));
            }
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

    // The game is playable without sound, so a machine without a sound device only warns.
    void startSound() {
        m_sound.load(assetDirectory());
        m_sound.mixer().setMusicVolume(static_cast<f32>(m_menu.options.music));
        m_sound.mixer().setVolume(static_cast<f32>(m_menu.options.volume));
        m_sound.mixer().setMusicVolume(static_cast<f32>(m_menu.options.music));
        std::vector<std::string> lines;
        for (const auto& [id, line] : m_radioLines) lines.push_back(id);
        m_sound.loadVoices(assetDirectory(), lines);
        auto output = audio::AudioOutput::open(m_sound.mixer());
        if (!output) return LOG_WARN("sound", "no sound: {}", output.error());
        m_audio = std::move(*output);
        LOG_INFO("sound", "playing on the default device");
    }

    void updateSound(f64 delta) {
        game::BodyWorld* world = m_voyage->world();
        game::Heard heard;
        if (world) {
            heard = world->ship().heard(m_voyage->sunDirection());
            world->place().hear(heard);
        }
        if (m_voyage->travelling()) { // in space, under drive
            heard = {};
            heard.air = 0.0;
            heard.engineOn = heard.boost = true;
            heard.throttle = 1.0;
        }
        if (world) {
            heard.scanning = world->play().session().scanProgress() > 0.0;
            heard.wanted = !m_menu.title() && world->play().session().rules().state().heat.level > 0;
        }
        heard.title = m_menu.title();
        m_sound.update(heard, delta);
        if (!world) return;
        if (world->play().takeAlarm()) m_sound.alarm();
        for (const gameplay::Notice::Type type : world->play().session().takeHeard()) {
            if (type == gameplay::Notice::Type::Discovery) m_sound.scanned();
            if (type == gameplay::Notice::Type::ItemGained) m_sound.collected();
            if (type == gameplay::Notice::Type::Radio) m_sound.radio();
            if (type == gameplay::Notice::Type::ObjectiveDone) m_sinceSave = kAutosaveSeconds; // worth keeping
        }
        // A recording of a line, where there is one, is played as it arrives.
        const auto& session = world->play().session();
        if (session.callCount() != m_callsHeard && !session.calls().empty()) m_sound.speak(session.calls().back().id);
        m_callsHeard = session.callCount();
    }

    void applyOptions() {
        const game::Options& o = m_menu.options;
        const std::string speed = std::to_string(o.mouseSpeed);
        Config look;
        look.set("bindings.look.x", "mouse_x*" + speed);
        look.set("bindings.look.y", "mouse_y*" + std::string(o.invertLook ? "-" : "") + speed);
        input.loadBindings(look);
        input.loadBindings(settings); // the player's own bindings still win
        if (m_voyage) {
            m_voyage->setFieldOfView(o.fieldOfView);
            m_voyage->setCameraMotion(o.cameraMotion);
        }
    }

    // Writes the save there and then, if there is a game worth writing: not from the title screen, not on the way
    // between bodies and not while the Wardens are after the player.
    void autosave() {
        if (!m_interactive || m_menu.title() || !m_voyage) return;
        game::BodyWorld* world = m_voyage->world();
        if (!world) return;
        gameplay::Session& session = world->play().session();
        if (session.rules().state().heat.level > 0 || session.rules().state().ship.hull <= 0.0) return;
        (void)session.save();
        m_sinceSave = 0.0;
    }

    void onStop() override {
        autosave();
        m_audio.reset();
        // tests/CMakeLists.txt fails planet_smoke on this message: a run that never draws the planet proves nothing.
        if (m_voyage && m_voyage->world() && m_voyage->world()->planet().patchesDrawn() == 0)
            LOG_ERROR("app", "the planet drew no patches");
        m_voyage.reset();
    }

    void onFixedUpdate(f64 step) override {
        if (m_voyage && !m_menu.open()) m_voyage->fixedUpdate(step);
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
        game::BodyWorld* world = m_voyage ? m_voyage->world() : nullptr;
        if (!world) return;
        game::PlanetView& planet = world->planet();
        world->play().drawUi();
        if (ImGui::Begin("Planet")) {
            const auto s = planet.stats();
            ImGui::Text("altitude %.0f m", planet.altitude());
            ImGui::Text("patches: %u drawn, %u resident (%zu MB), %u refused", planet.patchesDrawn(), s.resident,
                        s.residentBytes >> 20, s.refused);
            ImGui::Text("scenery: %zu objects", planet.objectsDrawn());
            if (world->ship().freeCamera())
                ImGui::TextUnformatted("W A S D: move, Q E: down and up, Shift: faster, right mouse: look");
        }
        ImGui::End();
        world->ship().debugUi();
    }

    void onHud() override {
        if (!m_voyage) return;
        if (!m_menu.title()) m_voyage->drawHud(m_menu.open() ? 0.0 : m_delta);
        if (!m_menu.open()) return;
        std::vector<std::pair<std::string, std::string>> log;
        if (game::BodyWorld* world = m_voyage->world())
            for (const std::string& id : world->play().session().rules().state().radio)
                if (const auto line = m_radioLines.find(id); line != m_radioLines.end())
                    log.emplace_back(line->second.speaker, line->second.text);
        m_hud.drawMenu(m_menu, log);
    }

    // The pause menu, by keys, pad or mouse. True while it has the game stopped, and on the frame that closes it, so
    // that the key or click that closed it does nothing else.
    bool updateMenu() {
        game::BodyWorld* world = m_voyage->world();
        const bool wasOpen = m_menu.open();
        game::MenuAction action = game::MenuAction::None;
        const auto before = std::tuple(m_menu.open(), m_menu.page(), m_menu.selected());
        if (input.pressed("ui.menu")) {
            m_menu.back();
        } else if (wasOpen) {
            if (input.pressed("ui.up")) m_menu.move(-1);
            if (input.pressed("ui.down")) m_menu.move(1);
            if (input.pressed("ui.left")) m_menu.change(-1);
            if (input.pressed("ui.right")) m_menu.change(1);
            const ImVec2 mouse = ImGui::GetCurrentContext() ? ImGui::GetIO().MousePos : ImVec2(-1, -1);
            const ImVec2 moved = ImGui::GetCurrentContext() ? ImGui::GetIO().MouseDelta : ImVec2(0, 0);
            const std::optional<size_t> under = m_hud.menuEntryAt(mouse.x, mouse.y);
            // A mouse left lying on an entry must not take the choice back from the keys.
            if (under && (moved.x != 0 || moved.y != 0)) m_menu.select(*under);
            const bool readOnly = m_menu.page() == game::PauseMenu::Page::Controls ||
                                  m_menu.page() == game::PauseMenu::Page::Log;
            if (input.pressed("ui.click") && (under || readOnly)) {
                if (under) m_menu.select(*under);
                action = m_menu.accept();
            } else if (input.pressed("ui.accept")) {
                action = m_menu.accept();
            }
            if (m_menu.page() == game::PauseMenu::Page::Settings) {
                applyOptions();
                m_optionsChanged = true;
            }
        }
        // A click for turning a page or choosing, a softer one for moving down it.
        const auto [wasUp, wasPage, wasSelected] = before;
        if (m_menu.open() != wasUp || m_menu.page() != wasPage)
            m_sound.menuChosen();
        else if (m_menu.selected() != wasSelected)
            m_sound.menuMoved();
        m_sound.mixer().setVolume(static_cast<f32>(m_menu.options.volume));
        m_sound.mixer().setMusicVolume(static_cast<f32>(m_menu.options.music));
        if (m_optionsChanged && m_menu.page() != game::PauseMenu::Page::Settings) {
            Config chosen;
            m_menu.options.write(chosen);
            if (const Status saved = chosen.save(userDataDirectory() + "/options.ini"); !saved)
                LOG_WARN("app", "settings were not saved: {}", saved.error());
            m_optionsChanged = false;
        }
        if (m_menu.open()) {
            if (!m_wasMenu) {
                m_resumeCapture = world && world->ship().mouseCaptured();
                if (world) world->ship().setMouseCaptured(window.get(), false);
                if (window) window->setMouseCaptured(m_looking = false);
            }
            // Quiet while paused, all but the menu's own sounds. The title screen and the settings page are heard.
            m_sound.mixer().setPaused(!m_menu.title() && m_menu.page() != game::PauseMenu::Page::Settings);
        } else if (wasOpen || m_wasMenu) {
            if (world && m_resumeCapture) world->ship().setMouseCaptured(window.get(), true);
            m_sound.mixer().setPaused(false);
            if (action == game::MenuAction::Continue && world) world->play().requestLoad();
            if (action == game::MenuAction::Save && world) world->play().requestSave();
            if (action == game::MenuAction::Load && world) world->play().requestLoad();
        }
        // Quitting from the title screen leaves the save alone; quitting a game keeps it, in onStop.
        if (action == game::MenuAction::Quit) {
            m_interactive &= wasOpen && m_quitFromPause;
            requestExit();
        }
        m_quitFromPause = m_menu.open() && !m_menu.title();
        m_wasMenu = m_menu.open();
        return wasOpen || m_menu.open();
    }

    void onUpdate(f64 delta, f64 alpha) override {
        m_delta = delta;
        const bool look = input.down("look.enable");
        if (m_voyage) {
            if (window && updateMenu()) return;
            if ((m_sinceSave += delta) >= kAutosaveSeconds) autosave();
            // The ship and walker capture the mouse themselves; with the free camera, the right button looks around.
            const bool looking = look && m_voyage->world() && m_voyage->world()->ship().freeCamera();
            if (window && looking != m_looking) window->setMouseCaptured(m_looking = looking);
            m_voyage->update(input, window.get(), delta, alpha);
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
        if (m_voyage) {
            m_voyage->setHandsHidden(m_menu.title());
            if (const Status drawn = m_voyage->render(scene, viewportSize().y, m_menu.open() ? 0.0 : m_delta);
                !drawn) {
                LOG_ERROR("app", "{}", drawn.error());
                m_voyage.reset();
                requestExit();
            }
            return;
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

    static constexpr f64 kAutosaveSeconds = 180.0;
    std::map<std::string, gameplay::RadioLine> m_radioLines;
    std::string m_savePath;
    f64 m_sinceSave = 0.0;
    u64 m_callsHeard = 0;
    bool m_interactive = false, m_wasMenu = false, m_quitFromPause = false, m_optionsChanged = false;
    game::Hud m_hud; // outlives the worlds, which draw through it
    game::PauseMenu m_menu;
    bool m_resumeCapture = false; // the mouse was steering when the menu opened
    std::unique_ptr<game::Voyage> m_voyage;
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
