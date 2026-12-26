#pragma once
// Draws what makes a world its own (place/place.h) and says how it can be heard.
#include "flight/station.h"
#include "flight/walker.h"
#include "place/place.h"
#include "planet_view.h"
#include "render_assets.h"
#include "sound/soundscape.h"

#include <map>
#include <memory>
#include <optional>
#include <string>

namespace exo::game {

class PlaceView : NonCopyable {
public:
    // `places` is assets/places/places.ini; `start` is where the ship is first parked. A model that was never built is left out with a warning. Between Device::beginFrame
    // and endFrame.
    static Result<std::unique_ptr<PlaceView>> create(render::Renderer& renderer, PlanetView& planet,
                                                     const std::string& assetDirectory,
                                                     const std::map<std::string, place::Place>& places,
                                                     const dvec3& start);

    // What a walker bumps into. Valid as long as this view.
    [[nodiscard]] std::vector<flight::Hull> hulls() const;
    // Moves things on by `delta` seconds and adds them. `scene.camera` and the sun must already be set.
    void render(render::RenderScene& scene, u32 viewportHeight, f64 delta);
    // Adds what can be heard of the place from where the camera last was.
    void hear(Heard& heard) const;

    [[nodiscard]] u32 propsStanding() const { return static_cast<u32>(m_standing.size()); }

private:
    struct Part {
        render::MeshHandle mesh;
        render::MaterialHandle material;
    };
    struct Level {
        f32 error = 0.0f;
        std::vector<Part> parts;
    };
    struct Model {
        std::vector<Level> levels; // finest first
        physics::Collider collider;
    };
    struct Standing {
        const Model* model = nullptr;
        dvec3 position{0.0};
        dquat orientation{1.0, 0.0, 0.0, 0.0};
    };
    struct Lamp {
        place::Light light;
        dvec3 position{0.0};
        render::MaterialHandle material;
        bool lit = false;
    };

    PlaceView(render::Renderer& renderer, PlanetView& planet) : m_renderer(renderer), m_assets(renderer), m_planet(planet) {}
    [[nodiscard]] Result<const Model*> model(const std::string& assetDirectory, const std::string& name);
    [[nodiscard]] dvec3 ground(const dvec3& middle, f64 east, f64 north) const;
    void draw(render::RenderScene& scene, f64 pixelsPerRadian, const Model& model, const dvec3& position,
              const dquat& orientation, f64 scale) const;

    render::Renderer& m_renderer;
    RenderAssets m_assets;
    PlanetView& m_planet;
    place::Place m_place, m_above; // the world's, and the station's
    std::map<std::string, Model> m_models;
    std::vector<Standing> m_standing;
    std::vector<Lamp> m_lamps;
    std::vector<dvec3> m_middles; // of the outposts, or the one starting place
    std::optional<flight::StationSite> m_station;
    place::Drift m_drift;
    render::MeshHandle m_ball;
    render::MaterialHandle m_mote, m_jet;
    f64 m_time = 0.0;
    // As the last frame had them, for hear().
    f64 m_outpost = 1e12, m_craft = 1e12, m_stationAway = 1e12; // metres
};

} // namespace exo::game
