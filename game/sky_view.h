#pragma once
// The sky of the game: the clock, the sun, the home planet's moon and the other planets (engine/universe).
#include "core/config.h"
#include "render/renderer.h"
#include "universe/system.h"

#include <memory>
#include <vector>

namespace exo::game {

class SkyView {
public:
    // The game begins in mid-morning at `start`, a unit vector in the planet surface frame.
    // Settings: game.day_minutes is how long a day takes to play, game.night_speed how much faster the night passes,
    // and game.start_hours moves the clock on from the first morning.
    // Between Device::beginFrame and endFrame.
    static Result<std::unique_ptr<SkyView>> create(render::Renderer& renderer, const PlanetDesc& home, u64 seed,
                                                   const dvec3& start, const Config& settings);

    // Moves the clock on by `delta` seconds of play. `up` is where the player is, for the length of the night.
    void update(f64 delta, const dvec3& up);
    // Seconds in the star system, kept in saves.
    [[nodiscard]] f64 time() const { return m_time; }
    void setTime(f64 seconds) { m_time = seconds; }
    [[nodiscard]] dvec3 sunDirection() const { return m_system.sunDirection(m_body, m_time); }
    // The body the player is at: the sky is drawn from there. The home planet to begin with.
    void setBody(u32 body) { m_body = body; }
    [[nodiscard]] const universe::StarSystem& system() const { return m_system; }
    // Sets the sun's light and adds the moon and planets. The camera and its frame must already be set.
    void render(render::RenderScene& scene, u32 viewportHeight);
    // The same from out in space, between bodies: the camera's position is measured from the middle of the body set,
    // which is then drawn too.
    void renderFromSpace(render::RenderScene& scene, u32 viewportHeight);

private:
    struct Shown {
        u32 body;
        render::MeshHandle mesh;
        render::MaterialHandle material;
    };

    explicit SkyView(render::Renderer& renderer) : m_renderer(renderer) {}

    render::Renderer& m_renderer;
    universe::StarSystem m_system;
    std::vector<Shown> m_near, m_planets; // m_near: home and the ice moon's planet, with their moons, at true size
    u32 m_body = 0;
    bool m_underfoot = true; // the body set is the ground underfoot, and not drawn as a ball
    f64 m_time = 0.0; // seconds in the star system
    f64 m_rate = 1.0; // of those per second of play
    f64 m_nightSpeed = 1.0;
};

} // namespace exo::game
