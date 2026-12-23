// Plays the whole first story with keys and mouse, as a player would: take off and land, get out, collect minerals on
// foot, repair the scanner, walk to the first wreck, fly to the other two, take the engine core, and leave the planet,
// saving and loading on the way. It uses the game's own planet, ship and play classes, wired as game/main.cpp wires them.
// Only the final choice is made by calling the game's code, because the test draws no interface to click. The test stops
// at the first thing that cannot be done. Pictures of the key moments are written beside the save and are not judged.
#include "app/application.h"
#include "play_view.h"
#include "story_sites.h"

#include <SDL3/SDL_scancode.h>

#include <cmath>
#include <cstdio>
#include <filesystem>
#include <functional>
#include <set>

using namespace exo;

namespace {

constexpr u32 kStepLimit = 1500; // frames a short step may take
constexpr u32 kTripLimit = 12000; // frames a walk or a flight may take
constexpr f64 kRadiansPerCount = 0.0025;
constexpr f64 kPi = 3.141592653589793;

class Playthrough final : public Application {
public:
    explicit Playthrough(std::string out) : Application("EXODUS playthrough"), m_out(std::move(out)) {}

    bool passed() const { return !m_script.empty() && m_step == m_script.size() && m_failures == 0; }

private:
    struct Step {
        std::string what;
        u32 limit;
        std::function<bool()> run; // true once the step is done
    };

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
        auto ship = game::ShipMode::create(*renderer, frames, planetFrames, *m_planet, input, settings);
        if (!ship) return Error{ship.error()};
        m_ship = std::move(*ship);
        std::filesystem::remove(m_out + "/slot.sav");
        auto play = game::PlayView::create(input, settings, *m_planet, *renderer, std::move(*content),
                                           EXODUS_SOURCE_ASSETS, m_out + "/slot.sav");
        if (!play) return Error{play.error()};
        m_play = std::move(*play);
        m_play->session().useShip();
        renderer->settings.shadows.enabled = false;
        writeScript();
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
        input.setMouseButton(1, false);
        m_held.clear();
        play();
        m_ship->update(input, nullptr, delta, alpha);
        m_play->update(input, delta, *m_ship);
    }

    void play() {
        if (m_step >= m_script.size()) return requestExit();
        Step& step = m_script[m_step];
        const bool done = step.run();
        if (!done && ++m_inStep < step.limit) return;
        std::printf("%s  %s  (%.0f s of play)\n", done ? "ok    " : "FAILED", step.what.c_str(), m_inStep * m_delta);
        if (!done) {
            ++m_failures;
            describe();
            m_step = m_script.size();
        } else {
            ++m_step;
            m_inStep = 0;
            m_phase = 0;
        }
        std::fflush(stdout);
    }

    void describe() {
        const gameplay::ShipRecord ship = m_ship->record();
        const dvec3 eye = m_planet->position();
        std::printf("      %s, %.0f m above the ground, %.0f m from the ship; ship %s, %.0f m above the ground\n",
                    m_ship->onFoot() ? "on foot" : "in the ship", heightAboveGround(eye),
                    glm::distance(eye, ship.position), ship.landed ? "landed" : "in the air",
                    heightAboveGround(ship.position));
        for (const gameplay::Landmark& l : m_play->session().landmarks())
            std::printf("      %s is %.0f m away\n", l.site.c_str(), glm::distance(eye, l.usePoint));
        const dvec3 local = glm::conjugate(ship.orientation) * (eye - ship.position);
        std::printf("      eyes at %.1f %.1f %.1f in the ship's axes, leg %u\n", local.x, local.y, local.z, m_phase);
        std::printf("      prompt: %s\n", m_play->session().prompt().c_str());
    }

    // --- the player ---

    void hold(u32 key) {
        input.setKey(key, true);
        m_held.insert(key);
    }
    // Pressed again every half second until the game has reacted.
    void tap(u32 key) {
        if (m_inStep % 10 == 0) hold(key);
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
    // Metres over the ground, ignoring height.
    [[nodiscard]] f64 flatDistance(const dvec3& a, const dvec3& b) const {
        return glm::length(glm::normalize(a) - glm::normalize(b)) * m_planet->surface().desc().radius;
    }

    // Moves the mouse so that the player looks at `mark`; returns how far off the heading is, radians.
    f64 aim(const dvec3& mark) {
        const dvec3 eye = m_planet->position();
        const dvec3 up = glm::normalize(eye), to = glm::normalize(mark - eye);
        const TangentFrame here = tangentFrame(up);
        const f64 yaw = std::atan2(glm::dot(to, here.east), glm::dot(to, here.north));
        const f64 pitch = std::asin(glm::clamp(glm::dot(to, up), -1.0, 1.0));
        const f64 turn = std::remainder(yaw - m_planet->yaw(), 2.0 * kPi);
        input.addMouseMotion({static_cast<f32>(turn / kRadiansPerCount),
                              static_cast<f32>((m_planet->pitch() - pitch) / kRadiansPerCount)});
        return std::abs(turn);
    }

    // Walks (running while far) until within `near` metres of `mark` over the ground. Steps aside and jumps when stuck.
    bool walkTo(const dvec3& mark, f64 near) {
        const dvec3 eye = m_planet->position();
        const f64 distance = flatDistance(eye, mark);
        if (distance <= near) return true;
        if (glm::distance(mark, m_heading) > 1.0) m_heading = mark, m_best = distance, m_since = 0, m_aside = 0;
        if (distance < m_best - 1.0) m_best = distance, m_since = 0;
        if (++m_since > 60) m_aside = 30 + 30 * (m_stuck % 3), m_since = 0, ++m_stuck;
        // Look level towards it, whatever its height.
        const f64 turn = aim(glm::normalize(mark) * glm::length(eye));
        if (m_aside > 0) {
            --m_aside;
            hold(m_stuck % 2 ? SDL_SCANCODE_A : SDL_SCANCODE_D);
            if (m_aside % 20 == 0) hold(SDL_SCANCODE_SPACE);
        }
        if (turn < 0.5) hold(SDL_SCANCODE_W);
        if (distance > 15.0) hold(SDL_SCANCODE_LSHIFT);
        return false;
    }

    // Flies to within a few metres of `mark` and lands.
    bool flyTo(const dvec3& mark) {
        const gameplay::ShipRecord r = m_ship->record();
        const f64 distance = flatDistance(r.position, mark);
        const f64 height = heightAboveGround(r.position);
        if (m_phase == 0) { // climb
            hold(SDL_SCANCODE_SPACE);
            if (!r.landed && height > 150.0) m_phase = 1;
            return false;
        }
        if (m_phase == 1) { // cruise
            const dvec3 up = glm::normalize(r.position);
            const auto level = [&](const dvec3& v) { return glm::normalize(v - up * glm::dot(v, up)); };
            const dvec3 nose = level(r.orientation * dvec3(0, 0, -1)), to = level(mark - r.position);
            const f64 off = std::atan2(glm::dot(glm::cross(nose, to), up), glm::dot(nose, to)); // left is positive
            if (std::abs(off) > 0.04 && distance > 8.0) hold(off > 0 ? SDL_SCANCODE_LEFT : SDL_SCANCODE_RIGHT);
            const f64 speed = std::abs(off) < 0.2 ? std::min(distance * 0.15, 100.0) : 0.0;
            const f64 wanted = speed / (150.0 + 0.065 * height);
            if (r.throttle < wanted - 0.02) hold(SDL_SCANCODE_W);
            if (r.throttle > wanted + 0.02) hold(SDL_SCANCODE_S);
            if (height < 80.0) hold(SDL_SCANCODE_SPACE);
            if (distance < 30.0 && glm::length(r.velocity) < 8.0) m_phase = 2;
            return false;
        }
        hold(SDL_SCANCODE_X);
        hold(SDL_SCANCODE_LCTRL);
        return r.landed;
    }

    // --- the story ---

    void add(std::string what, std::function<bool()> run, u32 limit = kStepLimit) {
        m_script.push_back({std::move(what), limit, std::move(run)});
    }
    [[nodiscard]] const gameplay::Landmark& landmark(const std::string& site) const {
        for (const gameplay::Landmark& l : m_play->session().landmarks())
            if (l.site == site) return l;
        std::fprintf(stderr, "no landmark at %s\n", site.c_str());
        std::abort();
    }
    [[nodiscard]] dvec3 beside(const dvec3& offset) const { // a point in the ship's own axes
        const gameplay::ShipRecord r = m_ship->record();
        return r.position + r.orientation * offset;
    }

    void getOut(const std::string& where) {
        add("get out of the ship " + where + " (B)", [this] {
            if (m_ship->onFoot()) return true;
            tap(SDL_SCANCODE_B);
            return false;
        });
    }

    void board() {
        // The hatch is on the left. Coming from the right, the way round is past the tail.
        add("walk back to the ship", [this] {
            const gameplay::ShipRecord r = m_ship->record();
            const dvec3 local = glm::conjugate(r.orientation) * (m_planet->position() - r.position);
            if (m_phase == 0) m_phase = local.x > -1.5 ? 1 : 3;
            if (m_phase == 1 && walkTo(beside({6.0, -1.0, 10.0}), 1.5)) m_phase = 2;
            if (m_phase == 2 && walkTo(beside({-5.0, -1.0, 10.0}), 1.5)) m_phase = 3;
            if (m_phase == 3 && walkTo(beside({-5.0, -1.0, -1.0}), 1.5)) m_phase = 4;
            return m_phase == 4 && walkTo(beside({-2.0, -1.0, -1.0}), 1.0);
        }, kTripLimit);
        add("get back in (B)", [this] {
            if (m_ship->flying()) return true;
            tap(SDL_SCANCODE_B);
            return false;
        });
    }

    void visit(const std::string& site, const std::string& interactable, const std::string& objective) {
        add("walk to the wreck at " + site, [this, site] { return walkTo(landmark(site).usePoint, 4.0); }, kTripLimit);
        add("scan the wreckage at " + site + " (hold F)", [this, site] {
            const gameplay::Landmark& l = landmark(site);
            if (state().scanned.contains(l.instance)) return true;
            if (aim(l.scanPoint) < 0.1) hold(SDL_SCANCODE_F);
            return false;
        });
        add("use " + interactable + " (V), completing \"" + objective + "\"", [this, site, interactable, objective] {
            if (m_inStep == 0) m_picture = "wreck-" + site;
            if (state().used.contains(interactable)) return state().completed.contains(objective);
            if (aim(landmark(site).usePoint) < 0.2 && m_inStep > 1) tap(SDL_SCANCODE_V);
            return false;
        }, 200);
    }

    void writeScript() {
        add("start in a landed ship", [this] {
            if (m_inStep < 40) return false;
            m_picture = "start";
            return m_ship->flying() && m_ship->record().landed;
        });
        add("take off (hold Space)", [this] {
            hold(SDL_SCANCODE_SPACE);
            return !m_ship->record().landed && heightAboveGround(m_ship->record().position) > 40.0;
        });
        add("land again (hold Left Ctrl), completing \"Go to ground\"", [this] {
            if (m_inStep < 30) return false; // let it stop climbing
            hold(SDL_SCANCODE_LCTRL);
            return m_ship->record().landed && state().completed.contains("go_to_ground");
        });
        getOut("at the start");
        add("take hold of the mouse (click)", [this] {
            if (m_inStep == 0) input.setMouseButton(1, true);
            return m_inStep > 2;
        });
        add("on foot, scan and collect 6 ferrite and 4 quartz", [this] { return gather(); }, kTripLimit);
        add("repair the scanner (T), completing \"Get the ship working\"", [this] {
            tap(SDL_SCANCODE_T);
            return state().upgrades.contains("scanner_repaired") && state().completed.contains("fix_scanner");
        }, 100);
        visit("bow", "bow_manifest", "bow");
        add("save on foot (F6), walk off, load (F9): back where saved, still on foot", [this] {
            const dvec3 eye = m_planet->position();
            switch (m_phase) {
            case 0:
                hold(SDL_SCANCODE_F6);
                m_mark = eye;
                m_phase = 1;
                return false;
            case 1:
                hold(SDL_SCANCODE_S);
                hold(SDL_SCANCODE_LSHIFT);
                if (flatDistance(eye, m_mark) > 20.0) hold(SDL_SCANCODE_F9), m_phase = 2;
                return false;
            default:
                return m_ship->onFoot() && flatDistance(eye, m_mark) < 3.0 && state().used.contains("bow_manifest");
            }
        }, 400);
        board();
        for (const auto& [site, thing] : {std::pair{"habitat", "habitat_recorder"}, {"core", "core_engine"}}) {
            const std::string name = site, interactable = thing;
            add("fly to " + name + " and land", [this, name] {
                const dvec3 at = landmark(name).usePoint;
                return flyTo(at + tangentFrame(glm::normalize(at)).east * 20.0);
            }, kTripLimit);
            getOut("at " + name);
            visit(name, interactable, name);
            if (name == "core")
                add("fit the engine core (T)", [this] {
                    tap(SDL_SCANCODE_T);
                    return state().upgrades.contains("engine_core");
                }, 100);
            board();
        }
        add("climb to orbit (hold Space), completing \"Leave\"", [this] {
            hold(SDL_SCANCODE_SPACE);
            return state().completed.contains("leave");
        }, 4 * kTripLimit);
        add("choose who gets the records (the game's code, not the button)", [this] {
            if (!state().offered.contains("records_bid")) return false;
            m_play->session().choose("records_bid", "haulers");
            m_picture = "orbit";
            return state().chosen.contains("records_bid");
        }, 100);
        add("save in orbit and load again: the story stays finished", [this] {
            if (m_inStep == 1) hold(SDL_SCANCODE_F6), m_mark = m_ship->record().position, m_completed = state().completed;
            if (m_inStep == 20) hold(SDL_SCANCODE_F9);
            if (m_inStep < 23) return false;
            return state().completed == m_completed && state().chosen.contains("records_bid") &&
                   heightAboveGround(m_ship->record().position) > heightAboveGround(m_mark) - 2000.0;
        }, 100);
    }

    // Goes to the nearest mineral still needed, scans it and picks it up.
    bool gather() {
        const bool ferrite = carried("ferrite") < 6, quartz = carried("lumen_quartz") < 4;
        if (!ferrite && !quartz) return true;
        gameplay::Session& session = m_play->session();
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
            return false;
        }
        if (goal->id != m_goal) m_goal = goal->id, m_onGoal = 0;
        if (++m_onGoal > kStepLimit) {
            std::printf("      gave up on a %s deposit %.0f m away\n", goal->scannable.c_str(), glm::distance(eye, mark));
            m_skipped.insert(goal->id);
            return false;
        }
        if (flatDistance(eye, mark) > 4.0) {
            walkTo(mark, 4.0);
            return false;
        }
        aim(mark);
        const gameplay::Deposit* aimed = session.target();
        if (!aimed || aimed->id != goal->id) return false;
        if (!state().scanned.contains(goal->id))
            hold(SDL_SCANCODE_F);
        else if (session.canCollect() && m_onGoal % 2 == 0)
            hold(SDL_SCANCODE_R);
        return false;
    }

    std::string m_out, m_picture;
    std::unique_ptr<game::PlanetView> m_planet;
    std::unique_ptr<game::ShipMode> m_ship;
    std::unique_ptr<game::PlayView> m_play;
    std::vector<Step> m_script;
    size_t m_step = 0;
    u32 m_inStep = 0, m_phase = 0, m_onGoal = 0, m_failures = 0;
    u32 m_since = 0, m_aside = 0, m_stuck = 0; // walking
    u64 m_goal = 0;
    f64 m_delta = 0.0, m_best = 0.0;
    dvec3 m_heading{0.0}, m_mark{0.0};
    std::set<u32> m_held;
    std::set<u64> m_skipped;
    std::set<std::string> m_completed;
};

} // namespace

int main(int argc, char** argv) {
    const std::string out = argc > 1 ? argv[1] : ".";
    std::filesystem::create_directories(out);
    std::string program = argv[0];
    std::vector<std::string> options = {"--headless", "--validation",  "--size",   "320x200",
                                        "--frames",   "1000000",       "--fixed-delta", "0.1"};
    std::vector<char*> arguments{program.data()};
    for (std::string& o : options) arguments.push_back(o.data());
    Playthrough game(out);
    const int code = game.run(static_cast<int>(arguments.size()), arguments.data());
    return game.passed() && code == 0 ? 0 : 1;
}
