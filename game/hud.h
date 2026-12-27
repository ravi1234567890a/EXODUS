#pragma once
// The in-game display: objective, markers, wanted level, ship readout, radio, scanner, messages and the pause menu.
// It draws what it is given over the picture and takes no input; PlayView and the game gather the data and handle
// the keys.
#include "hud_math.h"
#include "menu.h"
#include "render/camera.h"
#include "ship_mode.h"

#include <optional>
#include <string>
#include <utility>
#include <vector>

struct ImFont;

namespace exo::game {

struct HudMarker {
    std::string name;
    dvec3 position{0.0}; // planet surface frame
    f64 distance = 0;    // metres from the player
    bool ship = false;
};

// One thing that can be had over the radio or at the ship, chosen by its number.
struct HudService {
    std::string id; // the offer's id, which says what kind it is
    std::string text;
    std::string refusal; // why it cannot be had now, or empty
};

struct HudData {
    ShipReadout ship;
    std::vector<std::pair<std::string, std::string>> objectives; // title, hint
    std::vector<HudMarker> markers;
    std::string offer; // a question for the player, or empty
    std::vector<std::string> options;
    std::vector<HudService> services; // faction and station offers
    std::string station;              // the station's name, when some of the services are its own
    std::string servicesTitle = "Radio";
    std::string prompt; // what the buttons would do now, one per line
    f64 scanProgress = 0;
    std::vector<std::string> messages; // oldest first
    u64 messageCount = 0;              // ever posted
    std::vector<std::pair<std::string, std::string>> calls; // speaker and words, oldest first
    u64 callCount = 0;                                      // ever made
    std::string wanted;                // empty when nobody is looking
    i64 heat = 0, maxHeat = 3;
    bool accounts = true; // credits, debt and cargo mean something yet
    std::vector<std::string> standings;
    i64 credits = 0, debt = 0, cargo = 0, capacity = 0;
    std::vector<std::string> cargoItems;
};

class Hud {
public:
    // Does nothing without a window. A font that is missing leaves the built-in one.
    void loadFonts(const std::string& directory);
    void toggleHelp() { m_helpPinned = !m_helpPinned; }
    // All that is shown on the way between bodies.
    void drawTravel(const std::string& destination, f64 metres);
    void draw(const HudData& data, const render::Camera& camera, f64 delta);
    // Over everything else, on the title screen or while the game is paused. `log` is every radio line heard,
    // speaker and words, oldest first.
    void drawMenu(const PauseMenu& menu, const std::vector<std::pair<std::string, std::string>>& log);
    // The entry of the menu, as last drawn, under a point in the display's coordinates.
    [[nodiscard]] std::optional<size_t> menuEntryAt(f64 x, f64 y) const;
    // Another world has been built, whose session counts its messages from nothing.
    void newSession() {
        m_seen = m_callsSeen = 0;
        m_waiting.clear();
        m_callAge = 0.0;
    }

private:
    struct Message {
        std::string text;
        f64 age = 0;
    };
    ImFont *m_text = nullptr, *m_bold = nullptr;
    std::vector<Message> m_messages;
    std::vector<Box> m_menuEntries;
    u64 m_seen = 0, m_callsSeen = 0;
    std::vector<std::pair<std::string, std::string>> m_waiting; // radio lines not yet shown
    f64 m_callAge = 0.0;                                        // of the one shown, the first of m_waiting
    f64 m_modeAge = 0; // seconds since getting in or out, for the controls list
    bool m_wasOnFoot = false;
    bool m_wasRiding = false;
    bool m_helpPinned = false;
    float m_leftBottom = 0, m_rightBottom = 0; // how far down the top readouts reached last frame, pixels
};

} // namespace exo::game
