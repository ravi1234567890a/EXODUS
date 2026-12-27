#pragma once
// The game's rules: scanning, inventory, objectives, factions and Heat. They change a GameState and report what
// happened as notices. They know nothing about drawing, input or entities, and nothing here reads a graphics
// setting, so results cannot depend on one.
#include "gameplay/content.h"
#include "gameplay/state.h"

namespace exo::gameplay {

enum class ShipEvent { EnteredAtmosphere, Landed, TookOff, ReachedOrbit, Boarded, Disembarked, HardImpact, Destroyed };

// For the screen and the sound. `subject` is an id from Content.
struct Notice {
    enum class Type {
        Discovery,
        ItemGained,
        ItemLost,
        CargoFull,
        ObjectiveOpened,
        ObjectiveDone,
        Upgrade,
        Radio,
        Standing, // amount is the new level
        Offer,
        Heat, // amount is the new level
        Caught,
        JobDone,  // amount is the pay
        ShipLost // the ship was destroyed; the game puts a repaired one somewhere safe
    };
    Type type;
    std::string subject;
    i64 amount = 0;
};

enum class Standing { Hunted, Distrusted, Neutral, Trusted, Family };

// What the player is scanning this step.
struct ScanTarget {
    std::string scannable;
    u64 instance = 0; // unique for this particular rock, animal or wreck
    f64 distance = 0.0;
    dvec3 direction{0.0};
};

// What the pursuers can tell this step.
struct Pursuit {
    bool seen = false;
    bool inCover = false;
    bool inOrbit = false;
    f64 distanceFromLastSeen = 0.0; // metres
};

// A service as it stands for the player now.
struct Offer {
    std::string id;
    std::string text;    // what it is and what it gives or costs
    std::string refusal; // why it cannot be had now, or empty
};

class Rules {
public:
    // Both must outlive the rules.
    Rules(const Content& content, GameState& state) : m_content(content), m_state(state) {}

    void newGame(u64 planetSeed, u32 generatorVersion);
    // Call once after loading a save: opens what the data now says should be open.
    void resume();
    void advance(f64 seconds) { m_state.playTime += seconds; }

    void shipEvent(ShipEvent event);

    // Scanning: call every step while the scan button is held, and stopScan() when it is not.
    // Returns progress 0..1; 1 on the step the scan completes.
    f64 scan(const ScanTarget& target, f64 seconds);
    void stopScan() { m_scanInstance = 0, m_scanTime = 0.0; }
    [[nodiscard]] f64 scanRange(const Scannable& s) const;
    [[nodiscard]] std::string nameOf(const std::string& scannable) const;
    bool rename(const std::string& scannable, const std::string& name); // only what has been discovered

    // Inventory. False when nothing changed.
    bool collect(u64 deposit, const std::string& scannable);
    bool store(const std::string& item, i64 count);    // cargo -> ship
    bool withdraw(const std::string& item, i64 count); // ship -> cargo
    [[nodiscard]] i64 cargoUsed() const;
    [[nodiscard]] i64 count(const std::string& item) const; // carried and stored

    [[nodiscard]] bool canUse(const std::string& interactable) const;
    bool use(const std::string& interactable);
    [[nodiscard]] bool canCraft(const std::string& recipe) const;
    bool craft(const std::string& recipe); // at the ship; takes from storage first

    [[nodiscard]] Standing standing(const std::string& faction) const;
    bool choose(const std::string& choice, const std::string& option);
    // What the factions offer from where the player is. `atShip`: on foot beside it.
    [[nodiscard]] std::vector<Offer> services(bool atShip) const;
    bool buy(const std::string& service, bool atShip);
    // Jobs are listed with the services, ids "job:<id>", and taken or dropped with buy().
    [[nodiscard]] const Job* job() const;     // the one taken, or nullptr
    [[nodiscard]] std::string jobText() const; // what is left to do; empty without a job
    bool pullCrate();                          // at the salvage job's wreck
    void reportAtShip();                       // pays a finished job
    // The relay station (station.cpp). It answers from orbit, once the story allows and nobody is after the player.
    [[nodiscard]] bool stationOpen() const;
    [[nodiscard]] std::string stationRefusal() const; // why the berth is shut; empty while it is open
    [[nodiscard]] std::vector<Offer> stationOffers(); // ids "station:..."; moves the market on if it is time
    bool stationBuy(const std::string& id);
    void closeShipyard() { m_yard = false; } // on leaving the station
    // The ship being flown; nullptr if the data lists none. What its hold takes.
    [[nodiscard]] const ShipType* shipType() const;
    [[nodiscard]] i64 cargoCapacity() const;
    // What the crew aboard does to the ship's speed, together.
    [[nodiscard]] f64 crewSpeed() const;
    [[nodiscard]] std::string contractText() const;         // what is left to do; empty without a contract
    [[nodiscard]] i64 price(const std::string& item) const; // what the station pays for one unit now
    // The first faction that is hunting the player, or empty.
    [[nodiscard]] std::string hunter() const;
    void ambushed(); // one of their hunters got to the player

    // Heat rises only when a witness sees the player or an alarm goes off.
    void alarm(i64 level);
    void updatePursuit(const Pursuit& p, f64 seconds);
    void caught();

    [[nodiscard]] bool isOpen(const Objective& o) const;
    [[nodiscard]] std::vector<Notice> takeNotices() { return std::exchange(m_notices, {}); }
    [[nodiscard]] const GameState& state() const { return m_state; }
    [[nodiscard]] const Content& content() const { return m_content; }

private:
    void apply(const std::vector<Effect>& effects);
    [[nodiscard]] std::vector<Effect> priced(const std::vector<Effect>& effects, const std::string& faction,
                                             f64 sign) const;
    [[nodiscard]] std::string refusal(const Service& s) const;
    void loseCrate();
    void updateObjectives();
    void updateMarket();
    [[nodiscard]] std::vector<Offer> shipyardOffers() const;
    [[nodiscard]] i64 holdOf(const ShipType& ship) const;
    [[nodiscard]] i64 crewCargo() const;
    [[nodiscard]] i64 progress(const CrewMember& who) const; // towards what they ask
    void talk(const std::string& id);                        // hires them if they can be; else says what they want
    void debtCleared();
    [[nodiscard]] const Contract* contract() const;
    [[nodiscard]] std::vector<std::string> board() const;
    [[nodiscard]] i64 contractSize(const std::string& id) const; // as offered this period
    [[nodiscard]] std::vector<Effect> contractPay(const Contract& c, i64 size) const;
    [[nodiscard]] bool stateTaskMet(const Task& t) const;
    void setHeat(i64 level);
    void loseCargo();
    void addCargo(const std::string& item, i64 count);
    void take(const std::string& item, i64 count);
    void notify(Notice::Type type, std::string subject, i64 amount = 0) {
        m_notices.push_back({type, std::move(subject), amount});
    }

    const Content& m_content;
    GameState& m_state;
    std::vector<Notice> m_notices;
    std::set<std::string> m_announced; // objectives already reported as open
    u64 m_scanInstance = 0;
    bool m_yard = false; // the station's list shows its shipyard; not saved
    f64 m_scanTime = 0.0;
};

} // namespace exo::gameplay
