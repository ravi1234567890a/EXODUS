// EXODUS. A planet to fly over, from orbit to the ground. "--scene materials" shows the renderer's test scene instead.
#include "app/application.h"
#include "core/file.h"
#include "play_view.h"
#include "planet_view.h"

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
            const game::PlanetViewSettings view{
                .seed = static_cast<u64>(settings.getInt("game.seed", 7)),
                .startAltitude = settings.getFloat("game.start_altitude", 3000.0),
                .pixelError = settings.getFloat("graphics.terrain_pixel_error", 1.5)};
            auto planet = game::PlanetView::create(*renderer, *jobs, frames.create({}), assetDirectory(), view);
            if (!planet) return Error{planet.error()};
            m_planet = std::move(*planet);
            auto play = game::PlayView::create(input, settings, *m_planet, dataDirectory(),
                                               userDataDirectory() + "/saves/slot1.sav");
            if (!play) return Error{play.error()};
            m_play = std::move(*play);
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

    void onStop() override {
        // tests/CMakeLists.txt fails planet_smoke on this message: a run that never draws the planet proves nothing.
        if (m_planet && m_planet->patchesDrawn() == 0) LOG_ERROR("app", "the planet drew no patches");
        m_play.reset(); // it reads the planet
        m_planet.reset();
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
        if (!m_planet) return;
        m_play->drawUi();
        if (ImGui::Begin("Planet")) {
            const auto s = m_planet->stats();
            ImGui::Text("altitude %.0f m", m_planet->altitude());
            ImGui::Text("patches: %u drawn, %u resident (%zu MB), %u refused", m_planet->patchesDrawn(), s.resident,
                        s.residentBytes >> 20, s.refused);
            ImGui::TextUnformatted("W A S D: move, Q E: down and up, Shift: faster, right mouse: look");
        }
        ImGui::End();
    }

    void onUpdate(f64 delta, f64) override {
        const bool look = input.down("look.enable");
        if (window && look != m_looking) window->setMouseCaptured(m_looking = look);
        m_delta = delta;
        if (m_planet) {
            m_planet->update(input, delta);
            return m_play->update(input, delta);
        }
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
        if (m_planet) {
            m_planet->render(scene, viewportSize().y, m_delta);
            return m_play->drawMarkers(scene);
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

    std::unique_ptr<game::PlanetView> m_planet;
    std::unique_ptr<game::PlayView> m_play;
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
