#pragma once
// The in-game display: objective, markers, wanted level, ship readout, scanner and messages. It draws what it is
// given over the picture and takes no input; PlayView gathers the data and handles the keys.
#include "render/camera.h"
#include "ship_mode.h"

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

struct HudData {
    ShipReadout ship;
    std::vector<std::pair<std::string, std::string>> objectives; // title, hint
    std::vector<HudMarker> markers;
    std::string offer; // a question for the player, or empty
    std::vector<std::string> options;
    std::vector<std::pair<std::string, std::string>> services; // faction and station offers, with why not
    std::string servicesTitle = "RADIO";
    std::string prompt; // what the buttons would do now, one per line
    f64 scanProgress = 0;
    std::vector<std::string> messages; // oldest first
    u64 messageCount = 0;              // ever posted
    std::string wanted;                // empty when nobody is looking
    i64 heat = 0, maxHeat = 3;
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

private:
    struct Message {
        std::string text;
        f64 age = 0;
    };
    ImFont *m_text = nullptr, *m_bold = nullptr;
    std::vector<Message> m_messages;
    u64 m_seen = 0;
    f64 m_modeAge = 0; // seconds since getting in or out, for the controls list
    bool m_wasOnFoot = false;
    bool m_wasRiding = false;
    bool m_helpPinned = false;
    float m_leftBottom = 0, m_rightBottom = 0; // how far down the top readouts reached last frame, pixels
};

} // namespace exo::game
