#pragma once
// Rocks and plants on the planet: streams the cells around the camera and adds their models to the scene.
#include "render/renderer.h"
#include "scatter/streaming.h"
#include "scatter/visible.h"

#include <memory>
#include <string>

namespace exo::game {

class Scenery : NonCopyable {
public:
    // Between Device::beginFrame and endFrame. A model that was never built is left out with a warning.
    static Result<std::unique_ptr<Scenery>> create(render::Renderer& renderer, streaming::Scheduler& scheduler,
                                                   const PlanetSurface& surface, const std::string& assetDirectory);

    // Before Scheduler::update.
    void stream(const dvec3& camera) { m_streamer->update(camera); }
    // After it. Positions are in the planet surface frame, which must be the camera's frame.
    void draw(render::RenderScene& scene, f64 pixelsPerRadian);

    [[nodiscard]] size_t objectsDrawn() const { return m_visible.size(); }

    // Circles kept clear of rocks and plants, for what the story puts down.
    struct Clearing {
        dvec3 centre{0.0};
        f64 radius = 0.0; // metres
    };
    std::vector<Clearing> clearings;
    scatter::ViewSettings view;
    scatter::CollectedSet collected;

private:
    struct Part {
        render::MeshHandle mesh;
        render::MaterialHandle material;
    };
    using Lods = std::vector<std::vector<Part>>;

    Scenery(streaming::Scheduler& scheduler) : m_scheduler(scheduler) {}

    streaming::Scheduler& m_scheduler;
    std::unique_ptr<scatter::ScatterStreamer> m_streamer;
    std::vector<scatter::KindShapes> m_shapes;          // by kind
    std::vector<std::vector<Lods>> m_parts;             // by kind, then variant
    std::vector<scatter::Visible> m_visible;            // reused every frame
    std::vector<std::shared_ptr<const scatter::ScatterCell>> m_held;
    std::vector<const scatter::ScatterCell*> m_cells;
};

} // namespace exo::game
