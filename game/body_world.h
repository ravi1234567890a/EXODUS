#pragma once
// Everything that belongs to the one body the player is at: its ground and what grows on it, the ship parked or
// flying there, and the story played on it. Going to another body destroys this and creates the next one.
#include "place_view.h"
#include "play_view.h"
#include "planet_view.h"
#include "ship_mode.h"

#include <memory>
#include <string>

namespace exo::game {

struct BodyWorldContext { // what outlives the worlds
    render::Renderer& renderer;
    JobSystem& jobs;
    FrameTree& frames;
    flight::PlanetFrames planetFrames;
    Input& input;
    const Config& settings;
    Hud& hud;
    std::string assetDirectory;
    std::string savePath;
    std::map<std::string, place::Place> places; // assets/places/places.ini
};

class BodyWorld : NonCopyable {
public:
    // Between Device::beginFrame and endFrame.
    static Result<std::unique_ptr<BodyWorld>> create(const BodyWorldContext& context, const PlanetViewSettings& view,
                                                     gameplay::Content content);

    [[nodiscard]] PlanetView& planet() { return *m_planet; }
    [[nodiscard]] ShipMode& ship() { return *m_ship; }
    [[nodiscard]] PlayView& play() { return *m_play; }
    [[nodiscard]] PlaceView& place() { return *m_place; }

private:
    BodyWorld() = default;

    // Destroyed from the bottom up: the story and the ship read the planet.
    std::unique_ptr<PlanetView> m_planet;
    std::unique_ptr<ShipMode> m_ship;
    std::unique_ptr<PlayView> m_play;
    std::unique_ptr<PlaceView> m_place;
};

} // namespace exo::game
