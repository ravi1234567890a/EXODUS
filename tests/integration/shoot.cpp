// Screenshot tool, run by hand, not a test. It puts the game's own planet, sky, ship and play classes where the
// shots in shots.inc ask, without playing through, and saves 1080p pictures. It needs a window (the display is drawn
// only with one) and the built textures and models in assets/:
//   xvfb-run -a -s "-screen 0 1920x1080x24" exodus_shoot OUTDIR [shot-name,shot-name]
#include "app/application.h"
#include "flight/station.h"
#include "menu.h"
#include "place_view.h"
#include "play_view.h"
#include "sky_view.h"
#include "story_sites.h"
#include "planet/biome.h"
#include <SDL3/SDL_scancode.h>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <functional>
#include <map>
#include <set>
#include <thread>
using namespace exo;
using Clock = std::chrono::steady_clock;

struct Shot {
    std::string name; bool hud = false, menu = false; // menu: the pause menu over it
    std::function<void()> setup;           // first frame
    std::function<void()> after;           // once terrain has settled
    std::function<bool(u32)> act;          // every full frame i; true = take it now
    f64 settle = 25, delta = 1e-4; u32 full = 8;
};

class Shoot final : public Application {
public:
    Shoot(std::string out, std::string only) : Application("EXODUS shoot"), m_out(std::move(out)), m_only(std::move(only)) {}
private:
    Status onStart() override {
        for (const auto& [action, keys] : std::initializer_list<std::pair<const char*, const char*>>{
                 {"fly.forward", "key:W, key:S*-1"}, {"fly.right", "key:D, key:A*-1"}, {"fly.up", "key:E, key:Q*-1"},
                 {"fly.fast", "key:Left Shift"}, {"look.enable", "mouse:3"}, {"look.x", "mouse_x"}, {"look.y", "mouse_y"}}) {
            Config d; d.set(std::string("bindings.") + action, keys); input.loadBindings(d);
        }
        auto content = gameplay::Content::load(EXODUS_SOURCE_DATA);
        if (!content) return Error{content.error()};
        const FrameId inertial = frames.create({});
        const flight::PlanetFrames pf{inertial, frames.create(inertial)};
        auto planet = game::PlanetView::create(*renderer, *jobs, pf.surface, EXODUS_SOURCE_ASSETS,
                                               {.sites = game::siteRequests(*content)});
        if (!planet) return Error{planet.error()};
        m_planet = std::move(*planet);
        auto sky = game::SkyView::create(*renderer, m_planet->surface().desc(), game::PlanetViewSettings{}.seed,
                                         glm::normalize(m_planet->position()), settings);
        if (!sky) return Error{sky.error()};
        m_sky = std::move(*sky);
        m_planet->setSun(m_sky->sunDirection());
        auto ship = game::ShipMode::create(*renderer, frames, pf, *m_planet, input, settings, EXODUS_SOURCE_ASSETS);
        if (!ship) return Error{ship.error()};
        m_ship = std::move(*ship);
        if (const Status bike = m_ship->loadBike(EXODUS_SOURCE_ASSETS); !bike) return Error{bike.error()};
        m_hud.loadFonts(EXODUS_SOURCE_ASSETS "/fonts"); // the game does this itself, not the play view
        std::filesystem::remove(m_out + "/slot.sav");
        auto play = game::PlayView::create(input, settings, *m_planet, *renderer, m_hud, std::move(*content),
                                           EXODUS_SOURCE_ASSETS, m_out + "/slot.sav");
        if (!play) return Error{play.error()};
        m_play = std::move(*play);
        m_play->session().useShip();
        m_ship->setHulls(m_play->hulls());
        auto places = place::loadPlaces(EXODUS_SOURCE_ASSETS "/places/places.ini");
        if (!places) return Error{places.error()};
        auto place = game::PlaceView::create(*renderer, *m_planet, EXODUS_SOURCE_ASSETS, *places, m_ship->shipPosition());
        if (!place) return Error{place.error()};
        m_place = std::move(*place);
        m_sun = m_sky->sunDirection();
        makeShots();
        if (!m_only.empty())
            std::erase_if(m_shots, [&](const Shot& s) { return ("," + m_only + ",").find("," + s.name + ",") == std::string::npos; });
        return Ok{};
    }
    void onStop() override { m_place.reset(); m_play.reset(); m_ship.reset(); m_sky.reset(); m_planet.reset(); }
    void onFixedUpdate(f64 step) override { if (m_ship) m_ship->fixedUpdate(step); }
    void onHud() override {
        if (!m_play || m_at >= m_shots.size() || !m_shots[m_at].hud) return;
        m_play->drawHud(*m_ship, m_delta);
        if (!m_shots[m_at].menu) return;
        game::PauseMenu menu;
        menu.back(); // opens it
        m_hud.drawMenu(menu, {});
    }

    void onUpdate(f64 delta, f64 alpha) override {
        if (!m_play) return;
        m_delta = delta;
        for (const u32 k : m_held) input.setKey(k, false);
        m_held.clear();
        if (std::exchange(m_taken, false)) { ++m_at; m_frame = 0; }
        if (m_at >= m_shots.size()) return requestExit();
        Shot& s = m_shots[m_at];
        options.fixedDelta = 1e-4;
        if (m_frame == 0) { s.setup(); m_start = Clock::now(); m_fullAt = ~0u; m_morph = 0; }
        const f64 waited = std::chrono::duration<f64>(Clock::now() - m_start).count();
        if (m_fullAt == ~0u) {
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
            // Once the terrain has streamed in, some seconds of game time, or its level-of-detail morph never
            // finishes and the ground stays coarse under rocks, wrecks and the ship.
            if (m_frame > 20 && waited > s.settle) {
                options.fixedDelta = 0.05;
                if (++m_morph > kMorphFrames) { if (s.after) s.after(); m_fullAt = 0; }
            }
        } else {
            options.fixedDelta = s.delta;
            const bool now = s.act ? s.act(m_fullAt) : m_fullAt + 1 >= s.full;
            if (now) m_take = true;
            ++m_fullAt;
        }
        m_sky->update(delta, glm::normalize(m_planet->position()));
        m_planet->setSun(m_sky->sunDirection());
        m_ship->update(input, nullptr, delta, alpha);
        m_play->update(input, delta, *m_ship);
        ++m_frame;
    }
    void onRender(render::RenderScene& scene) override {
        if (!m_play || m_at >= m_shots.size()) return;
        m_planet->render(scene, viewportSize().y, m_delta);
        m_sky->render(scene, viewportSize().y);
        m_ship->render(scene);
        m_play->render(scene, viewportSize().y);
        m_place->render(scene, viewportSize().y, m_delta);
        if (const game::ShipReadout seat = m_ship->readout(); seat.onFoot && !seat.riding)
            m_play->renderHands(scene, viewportSize().y, m_delta);
        if (m_fullAt == ~0u) return scene.clear();
        if (m_take) {
            renderer->requestScreenshot(m_out + "/" + m_shots[m_at].name + ".png");
            std::printf("shot %s altitude %.0f\n", m_shots[m_at].name.c_str(), m_planet->altitude());
            std::fflush(stdout);
            m_take = false; m_taken = true;
        }
    }

    // --- helpers ---
    void hold(u32 k) { input.setKey(k, true); m_held.insert(k); }
    f64 radius() const { return m_planet->surface().desc().radius; }
    f64 groundAt(const dvec3& d) const {
        return std::max(m_planet->surface().elevation(d, 0.0), m_planet->surface().desc().seaLevel);
    }
    dvec3 above(const dvec3& d, f64 h) const { return glm::normalize(d) * (radius() + groundAt(glm::normalize(d)) + h); }
    // `metres` along the ground, bearing east of north.
    dvec3 step(const dvec3& p, f64 bearing, f64 metres) const {
        const TangentFrame f = tangentFrame(glm::normalize(p));
        return glm::normalize(glm::normalize(p) + (f.north * std::cos(bearing) + f.east * std::sin(bearing)) * (metres / radius()));
    }
    std::pair<f64, f64> aim(const dvec3& eye, const dvec3& to) const { // yaw, pitch
        const dvec3 up = glm::normalize(eye), t = glm::normalize(to - eye);
        const TangentFrame f = tangentFrame(up);
        return {std::atan2(glm::dot(t, f.east), glm::dot(t, f.north)), std::asin(glm::clamp(glm::dot(t, up), -1.0, 1.0))};
    }
    f64 sunBearing(const dvec3& p) const {
        const TangentFrame f = tangentFrame(glm::normalize(p));
        return std::atan2(glm::dot(m_sun, f.east), glm::dot(m_sun, f.north));
    }
    void freeCam(bool on) { if (m_ship->freeCamera() != on) { input.setKey(SDL_SCANCODE_F2, true); m_ship->update(input, nullptr, 0.0, 1.0); input.setKey(SDL_SCANCODE_F2, false); input.beginFrame(); } }
    void look(const dvec3& eye, f64 yaw, f64 pitch) { freeCam(true); m_planet->setPose(eye, yaw, pitch); }
    void park(const dvec3& d) { freeCam(false); m_ship->restore({}, above(d, 2.0), false); }
    void walker(const dvec3& stand, f64 yaw, f64 pitch) {
        freeCam(false);
        m_planet->setPose(above(stand, 1.7), yaw, pitch);
        m_ship->restore(m_ship->record(), above(stand, 0.05), true);
    }
    void flyAt(const dvec3& d, f64 height, f64 yaw, f64 pitch, f64 speed) {
        freeCam(false);
        gameplay::ShipRecord r = m_ship->record();
        r.placed = true; r.landed = false; r.gearDown = false; r.assist = true; r.hull = 1.0;
        r.position = above(d, height);
        const dvec3 up = glm::normalize(r.position);
        const TangentFrame f = tangentFrame(up);
        const dvec3 level = f.north * std::cos(yaw) + f.east * std::sin(yaw);
        const dvec3 fwd = glm::normalize(level * std::cos(pitch) + up * std::sin(pitch));
        const dvec3 right = glm::normalize(glm::cross(fwd, up));
        r.orientation = glm::quat_cast(glm::dmat3(right, glm::cross(right, fwd), -fwd));
        r.velocity = fwd * speed; r.angularVelocity = dvec3(0); r.throttle = speed > 0 ? 0.5 : 0.0;
        m_ship->restore(r, r.position, false);
    }
    dvec3 startPos() const { return m_start0; }

    // Searches the day side for the best direction by `score` (negative = unusable).
    dvec3 find(const std::function<f64(const dvec3&, const SurfaceSample&)>& score, f64 sunMin, f64 sunMax) const {
        Random rng(Seed{12345});
        dvec3 best = m_planet->sites()[0].direction; f64 bestScore = -1;
        for (int i = 0; i < 60000; ++i) {
            const f64 z = 1.0 - 2.0 * ((i + 0.5) / 60000.0), a = i * 2.399963229728653, r = std::sqrt(1 - z * z);
            const dvec3 d(r * std::cos(a), z, r * std::sin(a));
            const f64 c = glm::dot(d, m_sun);
            if (c < sunMin || c > sunMax) continue;
            const f64 v = score(d, m_planet->surface().sample(d, 50.0));
            if (v > bestScore) bestScore = v, best = d;
        }
        return best;
    }
    void makeShots();

    std::string m_out, m_only;
    std::unique_ptr<game::PlanetView> m_planet;
    std::unique_ptr<game::SkyView> m_sky;
    std::unique_ptr<game::ShipMode> m_ship;
    game::Hud m_hud;
    std::unique_ptr<game::PlayView> m_play;
    std::unique_ptr<game::PlaceView> m_place;
    std::vector<Shot> m_shots;
    size_t m_at = 0; u32 m_frame = 0, m_fullAt = ~0u; bool m_take = false, m_taken = false;
    u64 m_goal = 0;
    static constexpr u32 kMorphFrames = 60; // 3 s
    u32 m_morph = 0;
    dvec3 m_mark{0};
    Clock::time_point m_start;
    f64 m_delta = 0;
    dvec3 m_sun{0}, m_start0{0};
    std::set<u32> m_held;
};
#include "shots.inc"

int main(int argc, char** argv) {
    const std::string out = argv[1];
    Shoot game(out, argc > 2 ? argv[2] : "");
    std::string program = argv[0];
    std::vector<std::string> o = {"--size", "1920x1080", "--frames", "100000000", "--fixed-delta", "0.0001", "--no-vsync"};
    std::vector<char*> a{program.data()};
    for (auto& s : o) a.push_back(s.data());
    return game.run(static_cast<int>(a.size()), a.data());
}
