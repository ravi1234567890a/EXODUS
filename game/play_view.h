#pragma once
// The game played on the planet: buttons in, the session's state on screen. drawHud() is the player's display;
// drawUi() is a developer panel (F1).
#include "core/config.h"
#include "gameplay/session.h"
#include "hud.h"
#include "planet_view.h"
#include "platform/input.h"
#include "prop_model.h"
#include "render_assets.h"
#include "ship_mode.h"
#include "station_view.h"
#include "wreck_view.h"

#include <memory>

namespace exo::game {

class PlayView : NonCopyable {
public:
    // Reads the mission files and binds the foot.* actions; the player's own bindings in `settings` win.
    // `content` is what the planet's sites were placed from. Between Device::beginFrame and endFrame.
    static Result<std::unique_ptr<PlayView>> create(Input& input, const Config& settings, PlanetView& planet,
                                                    render::Renderer& renderer, Hud& hud, gameplay::Content content,
                                                    const std::string& assetDirectory, const std::string& savePath);

    // After the ship's update. Passes its events and state on; the foot.* buttons act only out of the pilot's seat,
    // since some of them steer the ship too.
    void update(const Input& input, f64 delta, ShipMode& ship);
    // The wrecks, and the markers. After the planet has set the camera.
    void render(render::RenderScene& scene, u32 viewportHeight);
    // The player's gloved hand and scanner, low in the view. After the camera has its final place, on foot only.
    void renderHands(render::RenderScene& scene, u32 viewportHeight, f64 delta);
    // The sky is the game's, not this view's: it says what time a save should hold, and takes the time a load found.
    void setSkyTime(f64 seconds) { m_session->reportSkyTime(seconds); }
    [[nodiscard]] std::optional<f64> takeLoadedSkyTime() { return std::exchange(m_loadedSkyTime, std::nullopt); }
    // Set when a load was asked for and the save is from another body: that body's name, empty for home. The owner
    // rebuilds the world there and then calls requestLoad().
    [[nodiscard]] std::optional<std::string> takeLoadElsewhere() { return std::exchange(m_elsewhere, std::nullopt); }
    void requestLoad() { m_load = true; }
    void requestSave() { m_save = true; }
    // The models of the ships the data lists, for ShipMode::loadShips.
    [[nodiscard]] std::vector<std::string> shipModels() const {
        std::vector<std::string> out;
        for (const auto& [id, ship] : m_content.ships) out.push_back(ship.model);
        return out;
    }
    // True once each time a Warden first sees or chases the player.
    [[nodiscard]] bool takeAlarm() { return std::exchange(m_alarm, false); }
    void drawUi();
    void drawHud(const ShipMode& ship, f64 delta);
    [[nodiscard]] std::vector<flight::Hull> hulls() const { return m_wrecks->hulls(); }
    [[nodiscard]] gameplay::Session& session() { return *m_session; }

private:
    PlayView(PlanetView& planet, render::Renderer& renderer, Hud& hud, gameplay::Content content)
        : m_assets(renderer), m_planet(planet), m_content(std::move(content)), m_hud(hud) {}

    RenderAssets m_assets;
    bool m_onFoot = false; // as of the last update, and not the free camera
    PlanetView& m_planet;
    gameplay::Content m_content;
    std::unique_ptr<WreckView> m_wrecks;
    f64 m_raised = 0.0; // 0 resting, 1 held up to scan
    std::unique_ptr<PropModel> m_deposits, m_warden, m_crate, m_mast, m_scanner;
    std::unique_ptr<StationView> m_station; // only over the home planet
    std::unique_ptr<gameplay::Session> m_session;
    Hud& m_hud;
    render::Camera m_camera; // as the last frame was drawn, for placing markers on screen
    f64 m_time = 0.0;                  // seconds of play, for the flashing lamps
    bool m_alarmed = false;            // a Warden was after the player a moment ago
    bool m_alarm = false;              // one has just started, and the sound of it is wanted
    bool m_save = false, m_load = false; // asked for by a panel button
    std::optional<f64> m_loadedSkyTime;
    std::optional<std::string> m_elsewhere;
};

} // namespace exo::game
