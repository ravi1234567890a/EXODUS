// Visits the station with the keys a player has: fly up to the berth, dock (V), sell what is in the hold, take a
// contract, buy a ship and take a pilot aboard on the number keys, then cast off. It starts beside the station with the story planet done, which the
// game loop test gets to the long way. Pictures are written to the folder named, with the game's display on them if
// run in a window (--window); the test does not judge them.
#include "app/application.h"
#include "play_view.h"
#include "story_sites.h"

#include <SDL3/SDL_scancode.h>

#include <cstdio>
#include <filesystem>
#include <set>

using namespace exo;

namespace {

constexpr u32 kStepLimit = 600; // frames any one step may take

class Visit final : public Application {
public:
    explicit Visit(std::string out) : Application("EXODUS station visit"), m_out(std::move(out)) {}

    bool passed() const { return m_step == Step::Done && m_failures == 0; }

private:
    enum class Step { Look, FlyIn, Dock, Sell, Contract, Shipyard, Buy, Crew, CastOff, Done };

    Status onStart() override {
        auto content = gameplay::Content::load(EXODUS_SOURCE_DATA);
        if (!content) return Error{content.error()};
        const FrameId inertial = frames.create({});
        const flight::PlanetFrames planetFrames{inertial, frames.create(inertial)};
        auto planet = game::PlanetView::create(*renderer, *jobs, planetFrames.surface, EXODUS_SOURCE_ASSETS,
                                               {.sites = game::siteRequests(*content)});
        if (!planet) return Error{planet.error()};
        m_planet = std::move(*planet);
        auto ship = game::ShipMode::create(*renderer, frames, planetFrames, *m_planet, input, settings,
                                           EXODUS_SOURCE_ASSETS);
        if (!ship) return Error{ship.error()};
        m_ship = std::move(*ship);
        auto play = game::PlayView::create(input, settings, *m_planet, *renderer, m_hud, std::move(*content),
                                           EXODUS_SOURCE_ASSETS, m_out + "/station.sav");
        if (!play) return Error{play.error()};
        m_play = std::move(*play);
        m_play->session().useShip();
        if (const Status ships = m_ship->loadShips(EXODUS_SOURCE_ASSETS, m_play->shipModels()); !ships)
            return Error{ships.error()};
        renderer->settings.shadows.enabled = false;

        gameplay::GameState state = m_play->session().rules().state();
        state.flags.insert("next_destination");
        state.upgrades.insert("engine_core");
        state.cargo["ferrite"] = 20;
        state.credits = 15000;
        m_play->session().adopt(std::move(state));
        m_ship->setEngineCore(true);

        // Below the station and to one side, nose on the berth.
        const flight::StationSite site =
            flight::stationAbove(m_planet->surface().desc(), m_planet->sites().front().direction);
        const dvec3 up = glm::normalize(site.berth);
        const dvec3 east = tangentFrame(up).east;
        gameplay::ShipRecord record;
        record.position = site.berth + east * 500.0 - up * 250.0;
        const dvec3 forward = glm::normalize(site.berth - record.position);
        const dvec3 right = glm::normalize(glm::cross(forward, up));
        record.orientation = glm::quat_cast(glm::dmat3(right, glm::cross(right, forward), -forward));
        record.placed = true;
        m_ship->restore(record, record.position, false);
        return Ok{};
    }

    void onFixedUpdate(f64 step) override {
        if (m_ship) m_ship->fixedUpdate(step);
    }

    void onHud() override {
        if (m_play) m_play->drawHud(*m_ship, m_delta);
    }

    void onStop() override {
        m_play.reset();
        m_ship.reset();
        m_planet.reset();
    }

    void onRender(render::RenderScene& scene) override {
        if (!m_play) return;
        m_planet->render(scene, viewportSize().y, m_delta);
        m_ship->render(scene);
        m_play->render(scene, viewportSize().y);
        if (m_picture.empty()) return scene.clear(); // nothing reads it, and drawing is slow on a software driver
        renderer->requestScreenshot(m_out + "/" + std::exchange(m_picture, {}) + ".png");
    }

    void onUpdate(f64 delta, f64 alpha) override {
        if (!m_play) return;
        m_delta = delta;
        for (const u32 key : m_held) input.setKey(key, false);
        m_held.clear();
        visit();
        m_ship->update(input, nullptr, delta, alpha);
        m_play->update(input, delta, *m_ship);
        ++m_inStep;
    }

    void hold(u32 key) {
        input.setKey(key, true);
        m_held.insert(key);
    }

    // The number key of the first offer whose id starts so; 0 if there is none that can be taken.
    u32 keyFor(const std::string& prefix) {
        const std::vector<gameplay::Offer> offers = m_play->session().services();
        for (size_t i = 0; i < offers.size() && i < 9; ++i)
            if (offers[i].id.starts_with(prefix) && offers[i].refusal.empty())
                return SDL_SCANCODE_1 + static_cast<u32>(i);
        return 0;
    }

    void next(Step step, bool ok, const char* what) {
        std::printf("%s  %s\n", ok ? "ok  " : "FAIL", what);
        m_failures += !ok;
        m_step = ok ? step : Step::Done;
        m_inStep = 0;
        if (m_step == Step::Done) requestExit();
    }

    void visit() {
        const game::ShipReadout ship = m_ship->readout();
        const gameplay::GameState& state = m_play->session().rules().state();
        const bool late = m_inStep > kStepLimit;
        switch (m_step) {
        case Step::Look:
            if (m_inStep == 30) m_picture = "station-1-approach";
            if (m_inStep > 31) next(Step::FlyIn, ship.speed < 5.0, "the ship holds still beside the station");
            break;
        case Step::FlyIn:
            if (!ship.canDock) hold(SDL_SCANCODE_W);
            if (ship.canDock || late) next(Step::Dock, ship.canDock, "fly in until the berth can take the ship (W)");
            break;
        case Step::Dock:
            if (m_inStep == 1) hold(SDL_SCANCODE_V);
            if (m_inStep == 100) m_picture = "station-2-docked";
            if (m_inStep > 101) {
                m_credits = state.credits;
                next(Step::Sell, ship.docked && ship.speed < 0.1, "dock (V)");
            }
            break;
        case Step::Sell:
            if (m_inStep == 1) {
                const u32 key = keyFor("station:sell:ferrite");
                if (key) hold(key);
            }
            if (m_inStep > 2) next(Step::Contract, state.credits > m_credits, "sell ferrite on its number key");
            break;
        case Step::Contract:
            if (m_inStep == 1) {
                const u32 key = keyFor("station:take:");
                if (key) hold(key);
            }
            if (m_inStep > 2) {
                m_picture = "station-3-contract";
                next(Step::Shipyard, !state.contract.empty(), "take a contract from the board");
            }
            break;
        case Step::Shipyard:
            if (m_inStep == 2) {
                const u32 key = keyFor("station:yard");
                if (key) hold(key);
            }
            if (m_inStep == 4) m_picture = "station-4-shipyard";
            if (m_inStep > 5) next(Step::Buy, keyFor("station:ship:mule") != 0, "open the shipyard");
            break;
        case Step::Buy:
            if (m_inStep == 1) {
                const u32 key = keyFor("station:ship:mule");
                if (key) hold(key);
            }
            if (m_inStep == 30) m_picture = "station-5-mule";
            if (m_inStep > 31)
                next(Step::Crew, m_play->session().rules().cargoCapacity() == 240, "buy the Mule: its hold is 240");
            break;
        case Step::Crew:
            // Crew only sign on with the debt paid, which takes far longer to earn than a test can run.
            if (m_inStep == 1) {
                gameplay::GameState paid = state;
                paid.debt = 0;
                paid.cargo["ferrite"] = 30;
                m_play->session().adopt(std::move(paid));
            }
            if (m_inStep == 3 && keyFor("station:ship:") == 0) {
                const u32 key = keyFor("station:yard");
                if (key) hold(key);
            }
            if (m_inStep == 10) m_picture = "station-6-crew";
            if (m_inStep == 12) {
                const u32 key = keyFor("station:crew:oza");
                if (key) hold(key);
            }
            if (m_inStep > 14) next(Step::CastOff, state.crew.contains("oza"), "take Oza aboard");
            break;
        case Step::CastOff:
            if (m_inStep == 1) hold(SDL_SCANCODE_V);
            if (m_inStep > 2 && m_inStep < 60) hold(SDL_SCANCODE_S); // back out
            if (m_inStep > 60)
                next(Step::Done, !ship.docked && ship.speed > 5.0 && keyFor("station:") == 0,
                     "cast off (V): the market is left behind");
            break;
        case Step::Done: break;
        }
    }

    std::string m_out;
    std::unique_ptr<game::PlanetView> m_planet;
    std::unique_ptr<game::ShipMode> m_ship;
    game::Hud m_hud;
    std::unique_ptr<game::PlayView> m_play;
    std::set<u32> m_held;
    std::string m_picture;
    Step m_step = Step::Look;
    u32 m_inStep = 0;
    int m_failures = 0;
    i64 m_credits = 0;
    f64 m_delta = 0.0;
};

} // namespace

int main(int argc, char** argv) {
    std::string out = ".";
    bool window = false;
    for (int i = 1; i < argc; ++i) {
        if (std::string(argv[i]) == "--window") window = true;
        else out = argv[i];
    }
    std::filesystem::create_directories(out);
    std::string program = argv[0];
    std::vector<std::string> options = {"--headless", "--validation",  "--size",   "320x200",
                                        "--frames",   "1000000",       "--fixed-delta", "0.05"};
    if (window) options.erase(options.begin()), options[2] = "1600x900";
    std::vector<char*> arguments{program.data()};
    for (std::string& o : options) arguments.push_back(o.data());
    Visit visit(out);
    const int code = visit.run(static_cast<int>(arguments.size()), arguments.data());
    return visit.passed() && code == 0 ? 0 : 1;
}
