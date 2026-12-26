// Plays the first story of the game with keys and mouse, as a player would: take off from the start, land, get out,
// walk to minerals, scan and collect them, repair the scanner at the ship, take off, save and load, visit the three
// wrecks, repair and ride the hover bike, fit the engine core, fly to orbit and answer the offer. It uses the game's own planet, ship and play
// classes, wired as game/main.cpp wires them, and only what a player has: no free camera and no calls into the
// session. Pictures of key moments are written beside the save, with the game's display on them if run in a window
// (--window); the test does not judge them. With --no-story it stops after save and load, for instrumented builds, which are too slow for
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
                      SaveOnFoot, WalkOff, LoadOnFoot, BoardForStory, Fly, OutAtWreck, UseWreck, BackToShip,
                      BikeParts, BikeHome, BikeRepair, BikeMount, BikeRide, BikeOff, Fit,
                      Aboard, ToOrbit, Choose, Done };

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
        auto play = game::PlayView::create(input, settings, *m_planet, *renderer, m_hud, std::move(*content),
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
        case Step::Gather:
            gather(6, 4, Step::Return);
            break;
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
            // Land, get out and save there.
            if (!m_ship->onFoot()) {
                if (!ship.landed) descend(ship);
                else if (m_inStep % 10 == 0) hold(SDL_SCANCODE_B);
                if (m_inStep > 3000) note(false, "land and get out"), next(Step::Done);
                return;
            }
            if (!m_onGround) m_onGround = m_inStep;
            if (m_inStep == m_onGround + 30) hold(SDL_SCANCODE_F6);
            if (m_inStep < m_onGround + 31) return;
            m_saved.player = m_planet->position();
            m_saved.ship = ship.position;
            next(Step::WalkOff);
            break;
        case Step::WalkOff:
            hold(SDL_SCANCODE_W);
            hold(SDL_SCANCODE_LSHIFT);
            finish(glm::distance(m_planet->position(), m_saved.player) > 20.0, Step::LoadOnFoot, "walk away from there");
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
            next(m_story ? Step::BoardForStory : Step::Done);
            break;
        case Step::BoardForStory: {
            if (!m_ship->onFoot()) { // already aboard
                next(Step::Fly);
                break;
            }
            board(ship);
            finish(m_ship->flying(), Step::Fly, "get back in", 3000);
            break;
        }
        case Step::Fly: {
            const gameplay::Landmark* mark = nextWreck();
            if (!mark) {
                next(Step::Fit);
                break;
            }
            // Land beside it, not on it.
            const TangentFrame here = tangentFrame(glm::normalize(mark->usePoint));
            // If there is nowhere flat on one side, try the next, as a player circling would.
            const f64 side = 1.5707963267948966 * static_cast<f64>(m_inStep / 1500);
            const bool there =
                flyAndLand(ship, mark->usePoint + (here.north * std::cos(side) + here.east * std::sin(side)) * 34.0);
            finish(there, Step::OutAtWreck, "fly to " + mark->site + " and land", 12000);
            break;
        }
        case Step::OutAtWreck:
            if (m_inStep % 10 == 0 && !m_ship->onFoot()) hold(SDL_SCANCODE_B);
            finish(m_ship->onFoot(), Step::UseWreck, "get out at the wreck", 100);
            break;
        case Step::UseWreck: {
            if (!m_at.empty() && state().used.contains(m_at)) {
                note(true, "walk to it and use it (V): " + m_at);
                m_picture = "7-" + m_at;
                m_at.clear();
                next(Step::BackToShip);
                break;
            }
            const gameplay::Landmark* mark = nextWreck();
            if (!mark) {
                next(Step::BackToShip);
                break;
            }
            m_at = mark->interactable;
            leaveTrail();
            // The way in is on one side. If walking straight at it gets nowhere, go round and try from another.
            const u32 turn = m_inStep / 500, part = m_inStep % 500;
            const TangentFrame there = tangentFrame(glm::normalize(mark->usePoint));
            const f64 side = 0.7853981633974483 * static_cast<f64>(turn * 3);
            const dvec3 ring = mark->usePoint + (there.north * std::cos(side) + there.east * std::sin(side)) * 28.0;
            if (turn > 0 && part < 250 && glm::distance(m_planet->position(), ring) > 4.0) walkPast(ship, ring);
            // A player can use it from anywhere within reach, and wreckage may stop them getting any closer.
            else if (glm::distance(m_planet->position(), mark->usePoint) > gameplay::Session::kReach - 1.0)
                walkPast(ship, mark->usePoint);
            else {
                lookAt(mark->usePoint);
                if (m_inStep % 10 == 0) hold(SDL_SCANCODE_V);
            }
            if (m_inStep > 5000) {
                const TangentFrame at = tangentFrame(glm::normalize(mark->usePoint));
                const dvec3 off = m_planet->position() - mark->usePoint;
                std::printf("      stuck %.1f m north %.1f m east of it\n", glm::dot(off, at.north), glm::dot(off, at.east));
                note(false, "walk to it and use it (V): " + mark->interactable);
                next(Step::Done);
            }
            break;
        }
        case Step::BackToShip: {
            const bool there = goBack(ship);
            const Step then = nextWreck() ? Step::BoardForStory : Step::Fit;
            // The Bow gave up a frame, stored aboard: get the bike going before leaving.
            const bool bike = state().storage.contains("bike_frame") && state().storage.at("bike_frame") > 0;
            finish(there, bike ? Step::BikeParts : then, "walk back to the ship", 6000);
            break;
        }
        case Step::BikeParts:
            leaveTrail();
            gather(8, 0, Step::BikeHome);
            break;
        case Step::BikeHome:
            finish(goBack(ship), Step::BikeRepair, "walk back to the ship with the ferrite", 6000);
            break;
        case Step::BikeRepair:
            tap(SDL_SCANCODE_T);
            if (m_inStep > 2) {
                note(state().upgrades.contains("hover_bike"), "repair the hover bike (T)");
                next(Step::BikeMount);
            }
            break;
        case Step::BikeMount: {
            const gameplay::BikeRecord bike = m_ship->bikeRecord();
            // It stands to the left of the ship, on the hatch side.
            if (glm::distance(m_planet->position(), bike.position) > 2.5) walkTowards(bike.position);
            else if (m_inStep % 10 == 0) hold(SDL_SCANCODE_B);
            if (finish(m_ship->riding(), Step::BikeRide, "walk to the bike and get on (B)", 1500))
                m_bikeStart = bike.position;
            break;
        }
        case Step::BikeRide:
            hold(SDL_SCANCODE_W);
            if (m_inStep == 60) m_picture = "8-riding";
            finish(glm::distance(m_ship->bikeRecord().position, m_bikeStart) > 60.0, Step::BikeOff,
                   "ride it away from the ship (W)", 600);
            break;
        case Step::BikeOff:
            if (m_inStep % 20 == 0 && m_ship->riding()) hold(SDL_SCANCODE_B); // once it has slowed
            finish(!m_ship->riding(), nextWreck() ? Step::BoardForStory : Step::Fit, "stop and get off the bike (B)", 600);
            break;
        case Step::Fit:
            tap(SDL_SCANCODE_T);
            if (m_inStep > 1) {
                note(state().upgrades.contains("engine_core"), "fit the engine core (T)");
                next(Step::Aboard);
            }
            break;
        case Step::Aboard:
            board(ship);
            finish(m_ship->flying(), Step::ToOrbit, "get in with the core fitted", 3000);
            break;
        case Step::ToOrbit:
            hold(SDL_SCANCODE_SPACE);
            finish(state().completed.contains("leave"), Step::Choose, "fly to orbit: the story's last objective", 30000);
            break;
        case Step::Choose:
            if (m_inStep == 0) note(state().offered.contains("records_bid"), "the buyer makes an offer");
            if (m_inStep == 1) m_picture = "6-orbit";
            tapAt(20, SDL_SCANCODE_2);
            if (m_inStep < 22) return;
            note(!state().chosen.empty(), "the offer can be answered (2)");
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
            hold((m_inStep / 200) % 2 ? SDL_SCANCODE_A : SDL_SCANCODE_D); // one side, then the other
            tapNow(SDL_SCANCODE_SPACE);
            if (m_stuck > 70) m_best = distance, m_stuck = 0;
        }
    }
    // To a point on the ship's hatch side: from the other side the hull is in the way, so go round the nose.
    void walkRound(const gameplay::ShipRecord& ship, const dvec3& goal) {
        const dvec3 local = glm::inverse(ship.orientation) * (m_planet->position() - ship.position);
        if (local.x < -1.5) return walkTowards(goal);
        // Out past the wing, then round one end and across. If the nose end gets nowhere, try the tail.
        const bool tail = (m_inStep / 700) % 2 == 1;
        const f64 end = tail ? 14.0 : -12.0;
        const bool past = tail ? local.z > 12.0 : local.z < -10.0;
        // Once out past the wing, stay out until well inside it again, so that the goal does not flicker.
        m_clear = local.x > 8.0 || (m_clear && local.x > 5.0);
        const dvec3 corner = past      ? dvec3(-6.0, -1.0, end)
                             : m_clear ? dvec3(10.0, -1.0, end)
                                       : dvec3(10.0, -1.0, local.z);
        walkTowards(ship.position + ship.orientation * corner);
    }
    // To anywhere: if the ship stands in the way, out past the wing and round the nose.
    void walkPast(const gameplay::ShipRecord& ship, const dvec3& goal) {
        const dquat toShip = glm::inverse(ship.orientation);
        const dvec3 from = toShip * (m_planet->position() - ship.position);
        const dvec3 to = toShip * (goal - ship.position);
        bool blocked = false;
        for (int i = 1; i <= 100; ++i) {
            const dvec3 p = glm::mix(from, to, i / 100.0);
            blocked = blocked || (std::abs(p.x) < 6.5 && p.z > -8.0 && p.z < 7.5);
        }
        if (!blocked) return walkTowards(goal);
        const f64 side = from.z > -10.0 ? (from.x < 0.0 ? -1.0 : 1.0) : (to.x < 0.0 ? -1.0 : 1.0);
        const f64 along = from.z > -10.0 && std::abs(from.x) < 8.0 ? from.z : -12.0;
        walkTowards(ship.position + ship.orientation * dvec3(side * 10.0, -1.0, along));
    }
    void tapNow(u32 key) {
        if (m_stuck % 15 == 0) hold(key);
    }

    void tapAt(u32 frame, u32 key) {
        if (m_inStep == frame) hold(key);
    }

    // The first wreck that still has something to use.
    [[nodiscard]] const gameplay::Landmark* nextWreck() const {
        for (const gameplay::Landmark& mark : m_play->session().landmarks())
            if (!mark.interactable.empty() && !state().used.contains(mark.interactable)) return &mark;
        return nullptr;
    }

    // Remembers where the player has walked: the way back.
    void leaveTrail() {
        if (m_trail.empty() || glm::distance(m_planet->position(), m_trail.back()) > 2.0)
            m_trail.push_back(m_planet->position());
    }

    // Walks back the way it came and then to the hatch. True once there.
    bool goBack(const gameplay::ShipRecord& ship) {
        const dvec3 hatch = ship.position + ship.orientation * dvec3(-2.0, -1.0, -1.0);
        const bool there = glm::distance(m_planet->position(), hatch) < 4.0;
        while (!m_trail.empty() && glm::distance(m_planet->position(), m_trail.back()) < 2.5) m_trail.pop_back();
        if (glm::distance(m_planet->position(), ship.position) < 15.0) m_trail.clear();
        // A point of the way back that cannot be reached is skipped, for the one before it.
        if (m_trail.size() != m_trailLeft) m_trailLeft = m_trail.size(), m_sinceTrail = 0;
        if (++m_sinceTrail > 200 && !m_trail.empty()) m_trail.pop_back();
        if (!there && !m_trail.empty()) walkTowards(m_trail.back());
        else if (!there) walkRound(ship, hatch);
        if (!there && m_inStep % 300 == 299) {
            const dvec3 local = glm::inverse(ship.orientation) * (m_planet->position() - ship.position);
            std::printf("      at %.1f %.1f %.1f from the ship, %zu steps of the way back left\n", local.x, local.y,
                        local.z, m_trail.size());
        }
        if (there) m_trail.clear();
        return there;
    }

    // Walks to the hatch and presses B.
    void board(const gameplay::ShipRecord& ship) {
        const dvec3 hatch = ship.position + ship.orientation * dvec3(-2.0, -1.0, -1.0);
        if (glm::distance(m_planet->position(), hatch) > 3.0) walkRound(ship, hatch);
        else if (m_inStep % 10 == 0) hold(SDL_SCANCODE_B);
    }

    // Holds down to land. If it has hung over the ground for a while, the ground is too steep: hop on and try again.
    void descend(const gameplay::ShipRecord& ship) {
        m_low = !ship.landed && heightAboveGround(ship.position) < 25.0 ? m_low + 1 : (m_low > 200 ? m_low + 1 : 0);
        if (m_low > 250) m_low = 0;
        if (m_low > 200) {
            hold(SDL_SCANCODE_SPACE);
            hold(m_low < 225 ? SDL_SCANCODE_W : SDL_SCANCODE_X);
        } else {
            hold(SDL_SCANCODE_LCTRL);
        }
    }

    // Flies with the keys: climb, turn towards the mark with the arrows, slow down and set down. True once landed
    // near it.
    bool flyAndLand(const gameplay::ShipRecord& ship, const dvec3& mark) {
        const dvec3 up = glm::normalize(ship.position);
        const dvec3 to = mark - ship.position;
        const dvec3 flat = to - up * glm::dot(to, up);
        const f64 distance = glm::length(flat);
        const f64 speed = glm::length(ship.velocity);
        const f64 height = heightAboveGround(ship.position);
        if (m_inStep % 400 == 0)
            std::printf("      %.0f m to go, %.0f m up, %.0f m/s, landed %d\n", distance, height, speed, ship.landed);
        if (ship.landed && distance < 80.0) return true;
        if (distance < 12.0 || (distance < 50.0 && speed < 4.0)) {
            if (speed > 8.0 && height > 20.0) hold(SDL_SCANCODE_X);
            else descend(ship);
            return false;
        }
        // High ground stands between: climb well clear before going fast.
        const f64 cruise = std::min(250.0, 40.0 + distance * 0.2);
        if (height < cruise) hold(SDL_SCANCODE_SPACE);
        if (ship.landed) return false;
        const dvec3 local = glm::inverse(ship.orientation) * flat;
        const f64 turn = std::atan2(-local.x, -local.z); // positive: to the left
        if (turn > 0.04) hold(SDL_SCANCODE_LEFT);
        if (turn < -0.04) hold(SDL_SCANCODE_RIGHT);
        const bool climbing = distance > 400.0 && height < 120.0;
        const f64 wanted = std::abs(turn) > 0.4 || climbing ? 0.0 : glm::clamp(distance * 0.15, 3.0, 120.0);
        if (speed < wanted - 4.0) hold(SDL_SCANCODE_W);
        if (speed > wanted + 4.0) hold(wanted < 6.0 ? SDL_SCANCODE_X : SDL_SCANCODE_S);
        return false;
    }

    // Goes to the nearest mineral still needed, scans it and picks it up.
    void gather(i64 wantFerrite, i64 wantQuartz, Step then) {
        const bool ferrite = carried("ferrite") < wantFerrite, quartz = carried("lumen_quartz") < wantQuartz;
        const std::string what = "scan and collect " + std::to_string(wantFerrite) + " ferrite and " +
                                 std::to_string(wantQuartz) + " quartz";
        gameplay::Session& session = m_play->session();
        if (!ferrite && !quartz) {
            note(true, what);
            note(state().discoveries.contains("ferrite") && state().discoveries.contains("lumen_quartz"),
                 "both minerals are recorded as discovered");
            next(then);
            return;
        }
        if (m_inStep > 6 * kStepLimit) {
            note(false, what + ": got " + std::to_string(carried("ferrite")) + " and " +
                            std::to_string(carried("lumen_quartz")));
            next(then);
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
    game::Hud m_hud;
    std::unique_ptr<game::PlayView> m_play;
    Step m_step = Step::Start;
    u32 m_inStep = 0, m_onGoal = 0, m_failures = 0;
    u64 m_goal = 0;
    u32 m_stuck = 0, m_onGround = 0, m_low = 0;
    dvec3 m_bikeStart{0.0};
    size_t m_trailLeft = 0;
    u32 m_sinceTrail = 0;
    bool m_clear = false; // walking round the ship: out past the wing
    std::string m_at; // the interactable being walked to
    std::vector<dvec3> m_trail;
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
    bool story = true, window = false;
    for (int i = 2; i < argc; ++i) {
        story = story && std::string(argv[i]) != "--no-story";
        window = window || std::string(argv[i]) == "--window";
    }
    std::filesystem::create_directories(out);
    std::string program = argv[0];
    std::vector<std::string> options = {"--headless", "--validation",  "--size",   "320x200",
                                        "--frames",   "1000000",       "--fixed-delta", "0.05"};
    if (window) options.erase(options.begin()), options[2] = "1600x900";
    std::vector<char*> arguments{program.data()};
    for (std::string& o : options) arguments.push_back(o.data());
    Playthrough game(out, story);
    const int code = game.run(static_cast<int>(arguments.size()), arguments.data());
    return game.passed() && code == 0 ? 0 : 1;
}
