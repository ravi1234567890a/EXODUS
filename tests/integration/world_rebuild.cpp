// Builds the world around the ship at home and on the moon by turns, as travel between bodies will. Each time the
// renderer must hold exactly what it held the last time in that place, and the new world must draw ground: a mesh or
// material left behind would fill the renderer after enough journeys.
#include "app/application.h"
#include "body_world.h"
#include "story_sites.h"
#include "universe/system.h"

#include <cstdio>
#include <filesystem>
#include <string>
#include <vector>

using namespace exo;

namespace {

constexpr int kWorlds = 4; // home, moon, home, moon
constexpr u32 kFramesPerWorld = 30;

class Rebuild final : public Application {
public:
    explicit Rebuild(std::string out) : Application("EXODUS world rebuild"), m_out(std::move(out)) {}

    bool passed() const { return m_built == kWorlds && m_failures == 0; }

private:
    Status onStart() override {
        auto content = gameplay::Content::load(EXODUS_SOURCE_DATA);
        if (!content) return Error{content.error()};
        m_content = std::move(*content);
        const FrameId inertial = frames.create({});
        m_planetFrames = {inertial, frames.create(inertial)};
        return build();
    }

    Status build() {
        const bool moon = m_built % 2 == 1;
        game::PlanetViewSettings view{.sites = game::siteRequests(m_content)};
        if (moon) view = {.airless = m_moon};
        auto world = game::BodyWorld::create({.renderer = *renderer,
                                              .jobs = *jobs,
                                              .frames = frames,
                                              .planetFrames = m_planetFrames,
                                              .input = input,
                                              .settings = settings,
                                              .hud = m_hud,
                                              .assetDirectory = EXODUS_SOURCE_ASSETS,
                                              .savePath = m_out + "/rebuild.sav"},
                                             view, m_content);
        if (!world) return Error{world.error()};
        m_world = std::move(*world);
        ++m_built;
        m_frame = 0;
        if (m_built == 1) {
            const universe::StarSystem system =
                universe::generateSystem(Seed{view.seed}.child("star system"), m_world->planet().surface().desc());
            for (const universe::Body& b : system.bodies)
                if (b.parent == static_cast<i32>(system.home) && !m_moon) m_moon = b.desc;
            if (!m_moon) return Error{"the home planet has no moon"};
        }
        const size_t meshes = renderer->meshes().size(), materials = renderer->materialCount();
        Held& before = m_held[moon ? 1 : 0];
        if (m_built <= 2) before = {meshes, materials};
        expect(meshes == before.meshes && materials == before.materials,
               "the renderer holds what it held the last time here");
        std::printf("world %d (%s): %zu meshes, %zu materials\n", m_built, moon ? "moon" : "home", meshes, materials);
        return Ok{};
    }

    void expect(bool holds, const char* what) {
        if (holds) return;
        std::printf("FAILED in world %d: %s\n", m_built, what);
        ++m_failures;
    }

    void onFixedUpdate(f64 step) override {
        if (m_world) m_world->ship().fixedUpdate(step);
    }

    void onUpdate(f64 delta, f64 alpha) override {
        if (!m_world) return;
        m_delta = delta;
        m_world->ship().update(input, nullptr, delta, alpha);
        m_world->play().update(input, delta, m_world->ship());
    }

    void onRender(render::RenderScene& scene) override {
        if (!m_world) return;
        if (m_frame == kFramesPerWorld) {
            expect(m_world->planet().patchesDrawn() > 0, "ground is drawn");
            if (m_built == kWorlds) return requestExit();
            // The old one first: two worlds do not fit in the renderer.
            m_world.reset();
            if (const Status next = build(); !next) {
                expect(false, next.error().c_str());
                return requestExit();
            }
        }
        ++m_frame;
        m_world->planet().render(scene, viewportSize().y, m_delta);
        m_world->ship().render(scene);
        m_world->play().render(scene, viewportSize().y);
    }

    void onStop() override { m_world.reset(); }

    std::string m_out;
    gameplay::Content m_content;
    flight::PlanetFrames m_planetFrames;
    game::Hud m_hud;
    std::unique_ptr<game::BodyWorld> m_world;
    struct Held {
        size_t meshes = 0, materials = 0;
    };
    Held m_held[2]; // at home, on the moon
    std::optional<PlanetDesc> m_moon;
    u32 m_frame = 0;
    int m_built = 0, m_failures = 0;
    f64 m_delta = 0.0;
};

} // namespace

int main(int argc, char** argv) {
    const std::string out = argc > 1 ? argv[1] : ".";
    std::filesystem::create_directories(out);
    std::string program = argv[0];
    std::vector<std::string> options = {"--headless", "--validation", "--size",        "192x120",
                                        "--frames",   "1000000",      "--fixed-delta", "0.016"};
    std::vector<char*> arguments{program.data()};
    for (std::string& o : options) arguments.push_back(o.data());
    Rebuild test(out);
    const int code = test.run(static_cast<int>(arguments.size()), arguments.data());
    return test.passed() && code == 0 ? 0 : 1;
}
