// Plays the first story of the game with keys and mouse, as a player would: take off from the start, land, get out,
// walk to minerals, scan and collect them, repair the scanner at the ship, take off, save and load, visit the three
// wrecks, fit the engine core and fly to orbit. It uses the game's own planet, ship and play classes, wired as
// game/main.cpp wires them. The long way between wrecks is made with the free camera (F2), and the one choice at the
// end is made by a call, as there is no screen to click. Pictures of key moments are written beside the save; the test
// does not judge them. With --no-story it stops after save and load, for instrumented builds, which are too slow for
// the rest.
#include "app/application.h"
#include "play_view.h"
#include "story_sites.h"

#include <SDL3/SDL_scancode.h>

#include <cmath>
#include <cstdio>
#include <filesystem>
#include <set>

using namespace exo;

namespace {

constexpr u32 kStepLimit = 1500; // frames any one step may take
constexpr f64 kRadiansPerCount = 0.0025;

class Playthrough final : public Application {
public:
    Playthrough(std::string out, bool story)
        : Application("EXODUS playthrough"), m_out(std::move(out)), m_story(story) {}

    bool passed() const { return m_step == Step::Done && m_failures == 0; }

private:
    enum class Step { Start, TakeOff, Land, LeaveShip, Gather, Return, Repair, Board, TakeOffAgain, Save, Drift, Load,
                      SaveOnFoot, WalkOff, LoadOnFoot, LandForStory, OutForStory, Wrecks, BackToShip, Fit, Aboard,
                      ToOrbit, Choose, Done };

    Status onStart() override {
        for (const auto& [action, keys] : std::initializer_list<std::pair<const char*, const char*>>{
                 {"fly.forward", "key:W, key:S*-1"}, {"fly.right", "key:D, key:A*-1"}, {"fly.up", "key:E, key:Q*-1"},
                 {"fly.fast", "key:Left Shift"}, {"look.enable", "mouse:3"}, {"look.x", "mouse_x"},
                 {"look.y", "mouse_y"}}) {
            Config defaults;
            defaults.set(std::string("bindings.") + action, keys);
            input.loadBindings(defaults);
        }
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
        std::filesystem::remove(m_out + "/slot.sav");
        auto play = game::PlayView::create(input, settings, *m_planet, *renderer, std::move(*content),
                                           EXODUS_SOURCE_ASSETS, m_out + "/slot.sav");
        if (!play) return Error{play.error()};
        m_play = std::move(*play);
        m_play->session().useShip();
        m_ship->setHulls(m_play->hulls());
        renderer->settings.shadows.enabled = false;
        return Ok{};
    }

    void onFixedUpdate(f64 step) override {
        if (m_ship) m_ship->fixedUpdate(step);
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
        // Drawing the ground takes a second a frame on a software driver, and nothing here reads the picture: the game
        // runs as usual, but the scene is only drawn when a picture is wanted.
        if (m_picture.empty()) return scene.clear();
        renderer->requestScreenshot(m_out + "/" + std::exchange(m_picture, {}) + ".png");
    }

    void onUpdate(f64 delta, f64 alpha) override {
        if (!m_play) return;
        m_delta = delta;
        for (const u32 key : m_held) input.setKey(key, false);
        input.setMouseButton(3, false);
        m_held.clear();
        play();
        m_ship->update(input, nullptr, delta, alpha);
        m_play->update(input, delta, *m_ship);
        ++m_inStep;
    }

    // --- the player ---

    void hold(u32 key) {
        input.setKey(key, true);
        m_held.insert(key);
    }
    // Once, on the first frame of the step.
    void tap(u32 key) {
        if (m_inStep == 0) hold(key);
    }

    [[nodiscard]] const gameplay::GameState& state() const { return m_play->session().rules().state(); }
    [[nodiscard]] i64 carried(const char* item) const {
        const auto it = state().cargo.find(item);
        return it == state().cargo.end() ? 0 : it->second;
    }
    [[nodiscard]] f64 heightAboveGround(const dvec3& p) const {
        const f64 radius = glm::length(p);
        const PlanetSurface& s = m_planet->surface();
        return radius - s.desc().radius - std::max(s.elevation(p / radius, 0.0), s.desc().seaLevel);
    }

    void note(bool holds, const std::string& what) {
        std::printf("%s  %s\n", holds ? "ok    " : "FAILED", what.c_str());
        std::fflush(stdout);
        m_failures += !holds;
    }
    void next(Step step) {
        m_step = step;
        m_inStep = ~0u; // 0 on the next frame, which is the step's first
    }
    // Ends the step when `done`, or gives up on it, and says which.
    bool finish(bool done, Step then, const std::string& what, u32 limit = kStepLimit) {
        if (!done && m_inStep < limit) return false;
        note(done, what);
        next(then);
        return true;
    }

    void play() {
        const gameplay::ShipRecord ship = m_ship->record();
        const f64 shipHeight = heightAboveGround(ship.position);
        switch (m_step) {
        case Step::Start:
            if (m_inStep < 40) return;
            m_picture = "1-start";
            finish(m_ship->flying() && ship.landed, Step::TakeOff, "the game starts with the player in a landed ship");
            break;
        case Step::TakeOff:
            hold(SDL_SCANCODE_SPACE);
            finish(!ship.landed && shipHeight > 40.0, Step::Land, "take off (hold Space)");
            break;
        case Step::Land:
            if (m_inStep < 30) return; // let it stop climbing
            hold(SDL_SCANCODE_LCTRL);
            if (finish(ship.landed, Step::LeaveShip, "land again (hold Left Ctrl)"))
                m_wantLandedCheck = true;
            break;
        case Step::LeaveShip:
            if (std::exchange(m_wantLandedCheck, false))
                note(state().completed.contains("go_to_ground"), "objective \"Go to ground\" is completed by landing");
            tap(SDL_SCANCODE_B);
            if (m_inStep == 2) input.setMouseButton(1, true); // a click: the mouse now turns the head
            if (m_inStep == 3) input.setMouseButton(1, false);
            if (m_inStep > 3) {
                m_picture = "2-out";
                finish(m_ship->onFoot(), Step::Gather, "get out of the ship (B) onto the ground");
            }
            break;
        case Step::Gather: gather(); break;
        case Step::Return: {
            const dvec3 beside = ship.position + ship.orientation * dvec3(-7.0, -1.0, -1.0);
            const bool there = glm::distance(m_planet->position(), beside) < 3.0;
            if (!there) walkRound(ship, beside);
            finish(there, Step::Repair, "walk back to the ship");
            break;
        }
        case Step::Repair:
            tap(SDL_SCANCODE_T);
            if (m_inStep > 1) {
                std::printf("      the player is %.0f m from the ship when repairing\n",
                            glm::distance(m_planet->position(), ship.position));
                note(state().upgrades.contains("scanner_repaired"), "repair the scanner (T)");
                note(state().completed.contains("fix_scanner"), "objective \"Get the ship working\" is completed");
                next(Step::Board);
            }
            break;
        case Step::Board: {
            const dvec3 hatch = ship.position + ship.orientation * dvec3(-2.0, -1.0, -1.0);
            if (glm::distance(m_planet->position(), hatch) > 3.0) walkRound(ship, hatch);
            else if (m_inStep % 10 == 0) hold(SDL_SCANCODE_B);
            finish(m_ship->flying(), Step::TakeOffAgain, "walk to the hatch and get in (B)");
            break;
        }
        case Step::TakeOffAgain:
            hold(SDL_SCANCODE_SPACE);
            finish(!ship.landed && shipHeight > 60.0, Step::Save, "take off again");
            break;
        case Step::Save:
            if (m_inStep < 60) return; // hover
            if (m_inStep == 60) {
                hold(SDL_SCANCODE_F6);
                m_picture = "4-saved-hovering";
                return;
            }
            m_saved = {ship.position, m_planet->position(), state().cargo, state().upgrades, state().completed,
                       state().collected.size()};
            note(std::filesystem::exists(m_out + "/slot.sav"), "save while flying (F6) writes a file");
            next(Step::Drift);
            break;
        case Step::Drift:
            hold(SDL_SCANCODE_SPACE);
            finish(glm::distance(ship.position, m_saved.ship) > 100.0, Step::Load, "fly on, away from the saved place");
            break;
        case Step::Load:
            tap(SDL_SCANCODE_F9);
            if (m_inStep < 3) return;
            std::printf("      ship %.1f m from where it was saved\n", glm::distance(ship.position, m_saved.ship));
            note(glm::distance(ship.position, m_saved.ship) < 5.0 && !ship.landed, "load (F9) puts the ship back in the air there");
            note(sameProgress(), "cargo, upgrades, objectives and taken minerals are as saved");
            m_picture = "5-loaded";
            next(Step::SaveOnFoot);
            break;
        case Step::SaveOnFoot:
            if (m_inStep == 0) hold(SDL_SCANCODE_F2);
            if (m_inStep == 30) hold(SDL_SCANCODE_F6);
            if (m_inStep < 31) return;
            m_saved.player = m_planet->position();
            m_saved.ship = ship.position;
            next(Step::WalkOff);
            break;
        case Step::WalkOff:
            hold(SDL_SCANCODE_W);
            hold(SDL_SCANCODE_LSHIFT);
            finish(glm::distance(m_planet->position(), m_saved.player) > 100.0, Step::LoadOnFoot,
                   "move away with the free camera");
            break;
        case Step::LoadOnFoot:
            tap(SDL_SCANCODE_F9);
            if (m_inStep < 3) return;
            std::printf("      player %.1f m and ship %.1f m from where they were saved\n",
                        glm::distance(m_planet->position(), m_saved.player), glm::distance(ship.position, m_saved.ship));
            note(glm::distance(m_planet->position(), m_saved.player) < 3.0 &&
                     glm::distance(ship.position, m_saved.ship) < 5.0,
                 "load outside the ship puts player and ship back");
            std::printf("      objectives completed:");
            for (const std::string& id : state().completed) std::printf(" %s", id.c_str());
            std::printf("\n");
            next(m_story ? Step::LandForStory : Step::Done);
            break;
        case Step::LandForStory: {
            if (m_inStep == 0) {
                hold(SDL_SCANCODE_F2);
                break;
            }
            // On a slope the ship slides for as long as down is held, so after a while move on and try again.
            const u32 phase = m_inStep % 300;
            if (m_inStep >= 300 && phase < 40) {
                hold(SDL_SCANCODE_SPACE);
                hold(SDL_SCANCODE_W);
            } else if (m_inStep >= 300 && phase < 45) {
                hold(SDL_SCANCODE_X); // throttle to nothing
            } else {
                hold(SDL_SCANCODE_LCTRL);
            }
            finish(m_ship->flying() && ship.landed, Step::OutForStory, "land for the trip to the wrecks", 3000);
            break;
        }
        case Step::OutForStory:
            tap(SDL_SCANCODE_F2);
            if (m_inStep > 1) next(Step::Wrecks);
            break;
        case Step::Wrecks: visitWrecks(); break;
        case Step::BackToShip: {
            const bool there = travel(ship.position, 10.0);
            finish(there, Step::Fit, "go back to the ship", 3000);
            break;
        }
        case Step::Fit:
            tap(SDL_SCANCODE_T);
            if (m_inStep > 1) {
                note(state().upgrades.contains("engine_core"), "fit the engine core (T)");
                next(Step::Aboard);
            }
            break;
        case Step::Aboard:
            tap(SDL_SCANCODE_F2);
            if (m_inStep > 1) finish(m_ship->flying(), Step::ToOrbit, "back at the controls (F2)");
            break;
        case Step::ToOrbit:
            hold(SDL_SCANCODE_SPACE);
            finish(state().completed.contains("leave"), Step::Choose, "fly to orbit: the story's last objective", 30000);
            break;
        case Step::Choose:
            note(state().offered.contains("records_bid"), "the buyer makes an offer");
            m_play->session().choose("records_bid", "cutters");
            note(!state().chosen.empty(), "the offer can be answered");
            m_picture = "6-orbit";
            next(Step::Done);
            break;
        case Step::Done: requestExit(); break;
        }
    }

    // Turns the free camera towards a point, and returns how far round it still is, radians.
    f64 lookAt(const dvec3& mark) {
        const dvec3 eye = m_planet->position();
        const dvec3 up = glm::normalize(eye), to = glm::normalize(mark - eye);
        const TangentFrame here = tangentFrame(up);
        const f64 yaw = std::atan2(glm::dot(to, here.east), glm::dot(to, here.north));
        const f64 pitch = std::asin(glm::clamp(glm::dot(to, up), -1.0, 1.0));
        const f64 turn = std::remainder(yaw - m_planet->yaw(), 6.283185307179586);
        input.setMouseButton(3, true);
        input.addMouseMotion({static_cast<f32>(turn / kRadiansPerCount),
                              static_cast<f32>((m_planet->pitch() - pitch) / kRadiansPerCount)});
        return turn;
    }
    void steerTowards(const dvec3& mark) {
        if (std::abs(lookAt(mark)) < 0.3) hold(SDL_SCANCODE_W);
    }

    // Walks towards a point; if something is in the way, hops and steps aside.
    void walkTowards(const dvec3& mark) {
        if (std::abs(lookAt(mark)) > 0.3) return;
        hold(SDL_SCANCODE_W);
        const f64 distance = glm::distance(m_planet->position(), mark);
        if (distance < m_best - 0.5 || distance > m_best + 10.0) m_best = distance, m_stuck = 0;
        if (++m_stuck > 40) {
            hold(SDL_SCANCODE_D);
            tapNow(SDL_SCANCODE_SPACE);
            if (m_stuck > 70) m_best = distance, m_stuck = 0;
        }
    }
    // To a point on the ship's hatch side: from the other side the hull is in the way, so go round the nose.
    void walkRound(const gameplay::ShipRecord& ship, const dvec3& goal) {
        const dvec3 local = glm::inverse(ship.orientation) * (m_planet->position() - ship.position);
        if (local.x < -3.0) return walkTowards(goal);
        const dvec3 corner(local.z < -8.0 ? -6.0 : std::max(local.x, 4.0), -1.0, -11.0);
        walkTowards(ship.position + ship.orientation * corner);
    }
    void tapNow(u32 key) {
        if (m_stuck % 15 == 0) hold(key);
    }

    // The free camera flies high over long distances and comes down at the end. True once within `near` metres.
    bool travel(const dvec3& mark, f64 near) {
        const f64 distance = glm::distance(m_planet->position(), mark);
        if (distance <= near) return true;
        const bool far = distance > 800.0;
        steerTowards(far ? mark + glm::normalize(mark) * 500.0 : mark);
        if (far) hold(SDL_SCANCODE_LSHIFT);
        return false;
    }

    // Each wreck has one thing to use, in any order.
    void visitWrecks() {
        const gameplay::Session& session = m_play->session();
        for (const gameplay::Landmark& mark : session.landmarks()) {
            if (mark.interactable.empty() || state().used.contains(mark.interactable)) continue;
            if (travel(mark.usePoint, 4.0)) {
                lookAt(mark.usePoint);
                if (m_inStep % 10 == 0) hold(SDL_SCANCODE_V);
            }
            if (m_inStep > 3000) {
                note(false, "use " + mark.interactable);
                next(Step::BackToShip);
            }
            return;
        }
        note(state().completed.contains("bow") && state().completed.contains("habitat") &&
                 state().completed.contains("core"),
             "read the manifest, play the recorder and pull the engine core (V)");
        next(Step::BackToShip);
    }

    // Goes to the nearest mineral still needed, scans it and picks it up.
    void gather() {
        const bool ferrite = carried("ferrite") < 6, quartz = carried("lumen_quartz") < 4;
        gameplay::Session& session = m_play->session();
        if (!ferrite && !quartz) {
            note(true, "scan and collect 6 ferrite and 4 quartz");
            note(state().discoveries.contains("ferrite") && state().discoveries.contains("lumen_quartz"),
                 "both minerals are recorded as discovered");
            next(Step::Return);
            return;
        }
        if (m_inStep > 6 * kStepLimit) {
            note(false, "scan and collect 6 ferrite and 4 quartz: got " + std::to_string(carried("ferrite")) + " and " +
                            std::to_string(carried("lumen_quartz")));
            next(Step::Return);
            return;
        }
        const PlanetDesc& planet = m_planet->surface().desc();
        const dvec3 eye = m_planet->position();
        const gameplay::Deposit* goal = nullptr;
        dvec3 mark{0.0};
        for (const gameplay::Deposit& d : session.nearby()) {
            if (!(d.scannable == "ferrite" ? ferrite : quartz) || m_skipped.contains(d.id)) continue;
            const dvec3 at = d.direction * (planet.radius + m_planet->surface().elevation(d.direction, 1.0) + 0.5);
            if (!goal || glm::distance(at, eye) < glm::distance(mark, eye)) goal = &d, mark = at;
        }
        if (!goal) {
            hold(SDL_SCANCODE_W); // nothing needed in sight: look further
            return;
        }
        if (goal->id != m_goal) m_goal = goal->id, m_onGoal = 0;
        if (++m_onGoal > kStepLimit) {
            std::printf("      gave up on a %s deposit %.0f m away\n", goal->scannable.c_str(), glm::distance(eye, mark));
            m_skipped.insert(goal->id);
            return;
        }

        // Walk up to it, then stand and look.
        if (glm::distance(eye, mark) > 4.0) return walkTowards(mark);
        lookAt(mark);

        const gameplay::Deposit* aimed = session.target();
        if (!aimed || aimed->id != goal->id) return;
        if (!state().scanned.contains(goal->id))
            hold(SDL_SCANCODE_F);
        else if (session.canCollect() && m_onGoal % 2 == 0) {
            if (!m_pictured) m_picture = "3-at-a-mineral", m_pictured = true;
            else hold(SDL_SCANCODE_R);
        }
    }

    [[nodiscard]] bool sameProgress() const {
        return state().cargo == m_saved.cargo && state().upgrades == m_saved.upgrades &&
               state().completed == m_saved.completed && state().collected.size() == m_saved.collected;
    }

    struct Saved {
        dvec3 ship{0.0}, player{0.0};
        std::map<std::string, i64> cargo;
        std::set<std::string> upgrades, completed;
        size_t collected = 0;
    };

    std::string m_out, m_picture;
    bool m_story;
    std::unique_ptr<game::PlanetView> m_planet;
    std::unique_ptr<game::ShipMode> m_ship;
    std::unique_ptr<game::PlayView> m_play;
    Step m_step = Step::Start;
    u32 m_inStep = 0, m_onGoal = 0, m_failures = 0;
    u64 m_goal = 0;
    u32 m_stuck = 0;
    f64 m_best = 0.0;
    f64 m_delta = 0.0;
    bool m_wantLandedCheck = false, m_pictured = false;
    std::set<u32> m_held;
    std::set<u64> m_skipped;
    Saved m_saved;
};

} // namespace

int main(int argc, char** argv) {
    const std::string out = argc > 1 ? argv[1] : ".";
    const bool story = argc <= 2 || std::string(argv[2]) != "--no-story";
    std::filesystem::create_directories(out);
    std::string program = argv[0];
    std::vector<std::string> options = {"--headless", "--validation",  "--size",   "320x200",
                                        "--frames",   "1000000",       "--fixed-delta", "0.05"};
    std::vector<char*> arguments{program.data()};
    for (std::string& o : options) arguments.push_back(o.data());
    Playthrough game(out, story);
    const int code = game.run(static_cast<int>(arguments.size()), arguments.data());
    return game.passed() && code == 0 ? 0 : 1;
}
