#pragma once
// One game being played: the rules, plus what needs a place in the world (which mineral the player is looking at,
// which lie nearby, where the save is). No window, input or drawing code, so it is tested like the rules.
#include "gameplay/deposits.h"
#include "gameplay/rules.h"
#include "gameplay/save.h"
#include "gameplay/wardens.h"

#include <deque>
#include <optional>

namespace exo::gameplay {

// Where the player's eyes are, in the planet's surface frame.
struct PlayerView {
    dvec3 position{0.0}; // metres from the planet's centre
    dvec3 forward{0.0, 0.0, -1.0};
    f64 yaw = 0.0, pitch = 0.0; // radians, yaw east of north; only stored in the save
    bool onFoot = true;         // only stored in the save
    bool exposed = false;       // standing in the world, where Wardens can see and catch: not flying, not a free camera
    bool flying = false;  // at the ship's controls
    bool docked = false;  // the ship is in the station's berth
};

struct PlayerButtons {
    bool scan = false;    // held
    bool collect = false; // pressed
    bool repair = false;  // pressed
    bool use = false;     // pressed
};

// Something the story put on the planet, such as a wreck: what can be scanned and used there.
struct Landmark {
    std::string site;         // id in Content::sites
    std::string scannable;    // empty if nothing to scan
    u64 instance = 0;         // unique, like a deposit's id
    dvec3 scanPoint{0.0};     // planet surface frame, metres
    std::string interactable; // empty if nothing to use
    dvec3 usePoint{0.0};
};

class Session : NonCopyable {
public:
    static constexpr f64 kSeeDistance = 300.0; // metres: deposits listed for drawing
    static constexpr f64 kReach = 8.0;         // metres from the eyes to collect
    static constexpr f64 kLandedHeight = 5.0;  // eyes this close to the ground count as having landed
    static constexpr f64 kShipReach = 15.0;    // metres from the eyes to the ship's middle, to work on it
    static constexpr size_t kMessages = 6;
    static constexpr f64 kAimCosine = 0.95;    // about 18 degrees either side of the middle of the view
    static constexpr f64 kUseAimCosine = 0.8;  // things in reach need less care

    // `content` and `surface` must outlive the session. Starts a new game.
    Session(const Content& content, const PlanetSurface& surface, u32 generatorVersion, std::string savePath);

    void newGame();
    // Carries the game on from another body's session, when the world has been rebuilt around the player.
    void adopt(GameState state);
    // The body named in the save file, to build its world before loading; nothing if there is no readable save.
    [[nodiscard]] std::optional<std::string> savedBody() const;
    // Which world the surface is, so that its own minerals lie there: "moon", "desert", "ice", or empty for home.
    void setWorld(std::string world) { m_world = std::move(world); }
    // `creature` is the animal nearest the middle of the view, if the world has one there.
    void update(const PlayerView& view, const PlayerButtons& buttons, f64 seconds,
                const std::optional<ScanTarget>& creature = std::nullopt);
    // How far away a creature can be worth looking for.
    [[nodiscard]] f64 creatureRange() const;
    // The animal the scanner points at. While there is one, no mineral is targeted.
    [[nodiscard]] const std::optional<ScanTarget>& creature() const { return m_creature; }
    // Where the game starts now, metres from the planet's centre. A save from before the landing area moved (world
    // generator 4) is brought here with its ship.
    void setHome(const dvec3& position) { m_home = position; }
    // Where the story's things are in this world. Not saved: they follow from the planet's seed.
    void setLandmarks(std::vector<Landmark> landmarks) { m_landmarks = std::move(landmarks); }
    [[nodiscard]] const std::vector<Landmark>& landmarks() const { return m_landmarks; }
    // What the use button would act on, or nullptr.
    [[nodiscard]] const Landmark* usable() const;
    // The landmark the scanner points at.
    [[nodiscard]] const std::optional<ScanTarget>& wreck() const { return m_wreck; }
    // The guards' posts, and what hides the player from them.
    void setWardens(const std::vector<dvec3>& posts, std::vector<Occluder> occluders) {
        m_wardens.place(posts, std::move(occluders));
    }
    [[nodiscard]] const Wardens& wardens() const { return m_wardens; }
    // Each faction's name and what it thinks of the player, and the wanted level, as lines for the screen.
    [[nodiscard]] std::vector<std::string> factionLines() const;
    [[nodiscard]] std::string wantedLine() const; // empty when there is nothing to say
    void choose(const std::string& choice, const std::string& option);
    // What the factions offer here, and taking the one at `index` of that list.
    [[nodiscard]] std::vector<Offer> services(); // not const: asking the station moves its market on
    void buy(size_t index);
    [[nodiscard]] bool crateInReach() const { return m_crate; }
    // Once flight reports its own events, the camera touching down no longer counts as a landing.
    void shipEvent(ShipEvent event);
    // For a game with a ship in it: only its events count as landing, and reportShip() keeps what a save holds.
    void useShip() { m_hasShip = true, m_cameraLands = false; }
    // Repairs and fitting happen at the ship. Always true in a game without one.
    [[nodiscard]] bool atShip() const;
    void reportShip(const ShipRecord& ship) { m_state.ship = ship; }
    void reportBike(const BikeRecord& bike) { m_state.bike = bike; }
    void reportSkyTime(f64 seconds) { m_state.skyTime = seconds; }

    [[nodiscard]] Status save();
    // Returns where the player was. The game in progress is untouched if loading fails.
    [[nodiscard]] Result<PlayerView> load();

    [[nodiscard]] const Rules& rules() const { return m_rules; }
    [[nodiscard]] const std::vector<Deposit>& nearby() const { return m_nearby; } // not yet collected
    [[nodiscard]] const Deposit* target() const;                                  // what the player is looking at
    [[nodiscard]] f64 targetDistance() const { return m_targetDistance; }
    [[nodiscard]] f64 scanProgress() const { return m_progress; }
    [[nodiscard]] bool canCollect() const;
    [[nodiscard]] std::string prompt() const; // what the buttons would do now
    [[nodiscard]] const std::deque<std::string>& messages() const { return m_messages; }
    [[nodiscard]] u64 messageCount() const { return m_posted; } // ever posted, so a display can time new ones
    // Someone speaking on the radio, kept apart from the notices so that it can be shown and voiced as speech.
    struct RadioCall {
        std::string id, speaker, text;
    };
    [[nodiscard]] const std::deque<RadioCall>& calls() const { return m_calls; } // the latest, oldest first
    [[nodiscard]] u64 callCount() const { return m_called; }                     // ever made
    void post(std::string message);
    // What has happened since the last call, for sounds. Only the newest are kept if nobody asks.
    [[nodiscard]] std::vector<Notice::Type> takeHeard() { return std::exchange(m_heard, {}); }

private:
    void refreshNearby(const dvec3& position);
    void findTarget(const PlayerView& view);
    void report();
    [[nodiscard]] std::string firstCraftable() const;

    const Content& m_content;
    const PlanetSurface& m_surface;
    u32 m_generator;
    std::string m_savePath;
    GameState m_state;
    Rules m_rules{m_content, m_state};
    Wardens m_wardens{m_content, m_surface};
    std::vector<Deposit> m_nearby;
    std::vector<dvec3> m_points; // where each nearby deposit is, parallel to m_nearby
    std::deque<std::string> m_messages;
    std::deque<RadioCall> m_calls;
    u64 m_called = 0;
    u64 m_posted = 0;
    std::vector<Notice::Type> m_heard;
    std::optional<ScanTarget> m_creature;
    std::optional<ScanTarget> m_wreck;
    std::optional<dvec3> m_home;
    std::vector<Landmark> m_landmarks;
    size_t m_usable = ~size_t{0};
    dvec3 m_scannedAround{0.0};
    size_t m_target = ~size_t{0};
    f64 m_targetDistance = 0.0;
    f64 m_progress = 0.0;
    bool m_cameraLands = true;
    bool m_crate = false;
    bool m_hasShip = false;
    bool m_inOrbit = false;
    bool m_docked = false; // in the station's berth, where its market and board are
    std::string m_world;
};

} // namespace exo::gameplay
