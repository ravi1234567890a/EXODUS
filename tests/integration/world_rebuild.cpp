// Travels between home and the moon and back, as the travel drive does it, loads a save made on the moon while at
// home, and goes on to the desert planet and the ice moon, twice each. Each time a world is built the renderer must
// hold exactly what it held the last time in that place, and the new world must draw ground: a mesh or material left
// behind would fill the renderer after enough journeys. The game must come along: what was owned, and the ship in the
// air at the other end.
#include "app/application.h"
#include "story_sites.h"
#include "voyage.h"

#include <cstdio>
#include <filesystem>
#include <string>
#include <vector>

using namespace exo;

namespace {

constexpr u32 kFramesPerWorld = 30;
constexpr u32 kTravelLimit = 2000; // frames

class Rebuild final : public Application {
public:
    explicit Rebuild(std::string out) : Application("EXODUS world rebuild"), m_out(std::move(out)) {}

    bool passed() const { return m_step == Step::Done && m_failures == 0; }

private:
    // Home, to the moon (and save there), home, to the moon again, home, then load the moon's save. From the moon to
    // the desert planet, home, and to the desert planet again.
    enum class Step { Home, Moon, HomeAgain, MoonAgain, HomeLast, Loaded, Desert, HomeFromDesert, DesertAgain, HomeAfterDesert, Ice, HomeFromIce, IceAgain, Done };

    Status onStart() override {
        auto content = gameplay::Content::load(EXODUS_SOURCE_DATA);
        if (!content) return Error{content.error()};
        std::filesystem::remove(m_out + "/rebuild.sav");
        const game::PlanetViewSettings view{.sites = game::siteRequests(*content)};
        const FrameId inertial = frames.create({});
        auto places = place::loadPlaces(std::string(EXODUS_SOURCE_ASSETS) + "/places/places.ini");
        if (!places) return Error{places.error()};
        auto voyage = game::Voyage::create({.renderer = *renderer,
                                            .jobs = *jobs,
                                            .frames = frames,
                                            .planetFrames = {inertial, frames.create(inertial)},
                                            .input = input,
                                            .settings = settings,
                                            .hud = m_hud,
                                            .assetDirectory = EXODUS_SOURCE_ASSETS,
                                            .savePath = m_out + "/rebuild.sav",
                                            .places = std::move(*places)},
                                           view, std::move(*content));
        if (!voyage) return Error{voyage.error()};
        m_voyage = std::move(*voyage);
        return Ok{};
    }

    void expect(bool holds, const char* what) {
        if (holds) return;
        std::printf("FAILED at step %d: %s\n", static_cast<int>(m_step), what);
        ++m_failures;
    }

    [[nodiscard]] bool atHome() const { return m_voyage->body() == m_voyage->system().home; }

    void onFixedUpdate(f64 step) override {
        if (m_voyage) m_voyage->fixedUpdate(step);
    }

    void onUpdate(f64 delta, f64 alpha) override {
        if (!m_voyage) return;
        m_delta = delta;
        m_voyage->update(input, nullptr, delta, alpha);
    }

    // The world has been drawn for a while: check it, and go on to the next one.
    void next() {
        game::BodyWorld& world = *m_voyage->world();
        const bool away = !atHome();
        const bool desert = m_voyage->body() == *m_voyage->neighbour();
        const bool ice = m_voyage->body() == *m_voyage->system().iceMoon;
        const char* where = ice ? "ice" : desert ? "desert" : away ? "moon" : "home";
        const size_t meshes = renderer->meshes().size(), materials = renderer->materialCount();
        std::printf("step %d (%s): %zu meshes, %zu materials\n", static_cast<int>(m_step), where,
                    meshes, materials);
        Held& before = m_held[ice ? 3 : desert ? 2 : away ? 1 : 0];
        if (!before.meshes) before = {meshes, materials};
        expect(meshes == before.meshes && materials == before.materials,
               "the renderer holds what it held the last time here");
        expect(world.planet().patchesDrawn() > 0, "ground is drawn");
        gameplay::Session& session = world.play().session();
        expect(session.rules().state().credits == m_credits || m_step == Step::Home, "what was owned came along");
        expect(session.rules().state().body.empty() != away, "the game knows which body it is on");
        if (m_step != Step::Home && m_step != Step::Loaded)
            expect(!world.ship().readout().landed && !world.ship().onFoot(), "the ship arrives in the air");
        m_credits = session.rules().state().credits;

        const bool wantDesert = m_step == Step::Loaded || m_step == Step::HomeFromDesert;
        const bool wantIce = m_step == Step::HomeAfterDesert || m_step == Step::HomeFromIce;
        if (m_step == Step::Desert || m_step == Step::DesertAgain) expect(desert, "this is the desert planet");
        if (m_step == Step::Ice || m_step == Step::IceAgain) expect(ice, "this is the ice moon");

        if (m_step == Step::Moon) expect(session.save().ok(), "saving on the moon");
        const bool wasHomeLast = m_step == Step::HomeLast;
        m_step = static_cast<Step>(static_cast<int>(m_step) + 1);
        m_frame = 0;
        if (m_step == Step::Done) return requestExit();
        if (wasHomeLast)
            world.play().requestLoad();
        else {
            if (wantDesert)
                while (m_voyage->destination() != m_voyage->neighbour()) m_voyage->chooseNext();
            if (wantIce)
                while (m_voyage->destination() != m_voyage->system().iceMoon) m_voyage->chooseNext();
            m_voyage->depart(*m_voyage->destination());
        }
    }

    void onRender(render::RenderScene& scene) override {
        if (!m_voyage) return;
        if (const Status drawn = m_voyage->render(scene, viewportSize().y, m_delta); !drawn) {
            expect(false, drawn.error().c_str());
            return requestExit();
        }
        if (m_voyage->travelling()) {
            expect(++m_travelled != kTravelLimit, "the drive arrives");
            if (m_travelled > kTravelLimit) requestExit();
            return;
        }
        m_travelled = 0;
        // After asking for the moon's save from home, the world there takes a frame or two to be asked for and built.
        if (m_step == Step::Loaded && atHome()) return;
        if (++m_frame == kFramesPerWorld) next();
    }

    void onStop() override { m_voyage.reset(); }

    std::string m_out;
    game::Hud m_hud;
    std::unique_ptr<game::Voyage> m_voyage;
    struct Held {
        size_t meshes = 0, materials = 0;
    };
    Held m_held[4]; // at home, on the moon, in the desert, on the ice
    Step m_step = Step::Home;
    i64 m_credits = 0;
    u32 m_frame = 0, m_travelled = 0;
    int m_failures = 0;
    f64 m_delta = 0.0;
};

} // namespace

int main(int argc, char** argv) {
    const std::string out = argc > 1 ? argv[1] : ".";
    std::filesystem::create_directories(out);
    std::string program = argv[0];
    std::vector<std::string> options = {"--headless", "--validation", "--size",        "192x120",
                                        "--frames",   "1000000",      "--fixed-delta", "0.25"};
    std::vector<char*> arguments{program.data()};
    for (std::string& o : options) arguments.push_back(o.data());
    Rebuild test(out);
    const int code = test.run(static_cast<int>(arguments.size()), arguments.data());
    return test.passed() && code == 0 ? 0 : 1;
}
