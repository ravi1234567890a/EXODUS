#include "core/file.h"
#include "gameplay/content.h"
#include "gameplay/deposits.h"
#include "gameplay/rules.h"
#include "gameplay/save.h"
#include "planet/biome.h"
#include "planet/crater_surface.h"
#include "planet/desert_surface.h"
#include "planet/ice_surface.h"

#include <doctest.h>

#include <optional>

#include <algorithm>
#include <array>
#include <filesystem>
#include <limits>
#include <set>

using namespace exo;
using namespace exo::gameplay;

namespace {

const Content& data() {
    static const Content content = [] {
        auto loaded = Content::load(EXO_GAME_DATA_DIR);
        REQUIRE_MESSAGE(loaded.ok(), (loaded.ok() ? "" : loaded.error()));
        return std::move(*loaded);
    }();
    return content;
}

bool has(const std::vector<Notice>& notices, Notice::Type type, const std::string& subject) {
    return std::any_of(notices.begin(), notices.end(),
                       [&](const Notice& n) { return n.type == type && n.subject == subject; });
}

void scanFully(Rules& rules, const std::string& what, u64 instance) {
    const ScanTarget target{what, instance, 5.0, dvec3(0, 0, 1)};
    for (int i = 0; i < 1000 && rules.scan(target, 0.1) < 1.0; ++i) {
    }
}

// Plays the first planet up to the point where the three sites open.
void repairScanner(Rules& rules) {
    rules.shipEvent(ShipEvent::Landed);
    scanFully(rules, "ferrite", 1);
    scanFully(rules, "lumen_quartz", 2);
    for (u64 d = 10; d < 12; ++d) REQUIRE(rules.collect(d, "ferrite"));
    for (u64 d = 20; d < 22; ++d) REQUIRE(rules.collect(d, "lumen_quartz"));
    REQUIRE(rules.craft("repair_scanner"));
}

// Flat grassland everywhere.
class Meadow final : public PlanetSurface {
public:
    Meadow() { m_desc.seed = {42}, m_desc.radius = 1.5e6, m_desc.maxElevation = 100, m_desc.minElevation = -100; }
    const PlanetDesc& desc() const override { return m_desc; }
    f64 elevation(const dvec3&, f64) const override { return 10.0; }
    SurfaceSample sample(const dvec3&, f64) const override {
        SurfaceSample s;
        s.elevation = 10.0;
        s.biomes[0] = 4;
        return s;
    }

private:
    PlanetDesc m_desc;
};

} // namespace

TEST_CASE("gameplay data: loads, and mistakes are refused with a reason") {
    CHECK(data().objectives.size() == 7);
    CHECK(data().factions.size() == 3);
    const auto refused = [](const char* text, const char* reason) {
        const auto r = Content::parse({text});
        REQUIRE_FALSE(r.ok());
        CHECK_MESSAGE(r.error().find(reason) != std::string::npos, r.error());
    };
    refused("[item.a]\nnmae = x\n", "unknown field 'nmae'");
    refused("[objective.a]\ntitle = A\ntasks = has nothing\n", "unknown item nothing");
    refused("[objective.a]\ntitle = A\ntasks = flag never_set\n", "unknown flag never_set");
    refused("[objective.a]\ntitle = A\ntasks = on landed\nafter = a\n", "can never open");
    refused("[recipe.a]\nname = A\neffects = give gold 1\n", "unknown item gold");
    refused("[tuning]\nstart = credits lots\n", "bad amount");
    refused("[thing.a]\nx = 1\n", "unknown kind");
}

TEST_CASE("gameplay data: biome names match the planet's table") {
    REQUIRE(kBiomeNameCount == planet::kBiomeCount);
    for (int i = 0; i < kBiomeNameCount; ++i)
        CHECK(std::string(kBiomeNames[i]) == planet::biomeName(static_cast<planet::Biome>(i)));
}

TEST_CASE("gameplay: the first planet can be finished with the sites in any order") {
    std::array<std::string, 3> sites = {"bow_manifest", "core_engine", "habitat_recorder"};
    int orders = 0;
    do {
        GameState state;
        Rules rules(data(), state);
        rules.newGame(7, 1);
        CHECK(state.debt == 40000);
        CHECK(rules.standing("cutters") == Standing::Distrusted);
        CHECK(rules.standing("haulers") == Standing::Neutral);
        repairScanner(rules);
        CHECK(state.completed.contains("fix_scanner"));
        // A flight made before the core is fitted must not count towards leaving.
        rules.shipEvent(ShipEvent::ReachedOrbit);
        for (const auto& site : sites) REQUIRE(rules.use(site));
        CHECK_FALSE(rules.use(sites[0]));
        rules.shipEvent(ShipEvent::ReachedOrbit);
        CHECK_FALSE(state.completed.contains("leave"));
        REQUIRE(rules.craft("fit_engine_core"));
        CHECK_FALSE(state.completed.contains("leave"));
        rules.shipEvent(ShipEvent::ReachedOrbit);
        CHECK(state.completed.size() == 6);
        CHECK(state.offered.contains("records_bid"));
        REQUIRE(rules.choose("records_bid", "cutters"));
        CHECK_FALSE(rules.choose("records_bid", "haulers"));
        CHECK(state.debt == 30000);
        CHECK(rules.standing("cutters") == Standing::Trusted); // the first friend
        CHECK(rules.standing("haulers") == Standing::Distrusted);
        ++orders;
    } while (std::next_permutation(sites.begin(), sites.end()));
    CHECK(orders == 6);
}

TEST_CASE("gameplay: a site visited early still counts once its objective opens") {
    GameState state;
    Rules rules(data(), state);
    rules.newGame(7, 1);
    REQUIRE(rules.use("bow_manifest"));
    CHECK_FALSE(state.completed.contains("bow"));
    repairScanner(rules);
    CHECK(state.completed.contains("bow"));
}

TEST_CASE("gameplay: scanning takes time, needs range, and counts each thing once") {
    GameState state;
    Rules rules(data(), state);
    rules.newGame(7, 1);
    const ScanTarget far{"ferrite", 1, 40.0, dvec3(0, 0, 1)};
    CHECK(rules.scan(far, 10.0) == 0.0);
    ScanTarget near = far;
    near.distance = 10.0;
    CHECK(rules.scan(near, 1.0) == doctest::Approx(0.5));
    rules.stopScan(); // letting go starts over
    CHECK(rules.scan(near, 1.0) == doctest::Approx(0.5));
    CHECK(rules.scan(near, 1.0) == 1.0);
    CHECK(state.credits == 50);
    CHECK(rules.scan(near, 10.0) == 0.0);
    near.instance = 2;
    CHECK(rules.scan(near, 2.0) == 1.0);
    CHECK(state.discoveries.at("ferrite").count == 2);
    CHECK(state.credits == 50); // paid for the first only

    state.upgrades.insert("scanner_repaired");
    CHECK(rules.scan({"ferrite", 3, 40.0, {}}, 2.0) == 1.0);

    CHECK_FALSE(rules.rename("grazer", "Bob"));
    REQUIRE(rules.rename("ferrite", "  Red\nstone  "));
    CHECK(rules.nameOf("ferrite") == "Redstone");
    REQUIRE(rules.rename("ferrite", std::string(31, 'a') + "\xC3\xA9"));
    CHECK(rules.nameOf("ferrite") == std::string(31, 'a'));
    REQUIRE(rules.rename("ferrite", ""));
    CHECK(rules.nameOf("ferrite") == "Ferrite");
}

TEST_CASE("gameplay: a full bag leaves the deposit where it is") {
    GameState state;
    Rules rules(data(), state);
    rules.newGame(7, 1);
    u64 id = 1;
    while (rules.collect(id, "ferrite")) ++id;
    CHECK(rules.cargoUsed() <= data().tuning.cargoCapacity);
    CHECK_FALSE(state.collected.contains(id));
    CHECK(has(rules.takeNotices(), Notice::Type::CargoFull, "ferrite"));
    REQUIRE(rules.store("ferrite", 100000));
    CHECK(rules.cargoUsed() == 0);
    CHECK(rules.collect(id, "ferrite"));
    CHECK_FALSE(rules.collect(id, "ferrite"));
    REQUIRE(rules.withdraw("ferrite", 100000));
    CHECK(rules.cargoUsed() <= data().tuning.cargoCapacity);
}

TEST_CASE("gameplay: Heat is lost by the rule of its level, and capture takes only cargo") {
    GameState state;
    Rules rules(data(), state);
    rules.newGame(7, 1);
    rules.collect(1, "ferrite");
    state.storage["lumen_quartz"] = 5;
    scanFully(rules, "grazer", 9);

    rules.alarm(2);
    rules.alarm(1); // a second witness never lowers it
    CHECK(state.heat.level == 2);
    rules.updatePursuit({false, false, false, 0}, 60.0); // unseen is not enough at level 2
    CHECK(state.heat.level == 2);
    rules.updatePursuit({false, true, false, 0}, 11.0);
    rules.updatePursuit({true, true, false, 0}, 1.0); // seen again: the clock restarts
    rules.updatePursuit({false, true, false, 0}, 11.0);
    CHECK(state.heat.level == 2);
    rules.updatePursuit({false, true, false, 0}, 1.0);
    CHECK(state.heat.level == 0);

    rules.alarm(9);
    CHECK(state.heat.level == 3);
    rules.updatePursuit({false, false, false, 100}, 60.0);
    CHECK(state.heat.level == 3);
    rules.updatePursuit({false, false, false, 2000}, 10.0);
    CHECK(state.heat.level == 0);

    rules.alarm(1);
    state.storage["engine_core"] = 1;
    state.cargo["bike_frame"] = 1;
    rules.caught();
    CHECK(state.heat.level == 0);
    CHECK_FALSE(state.cargo.contains("ferrite"));
    CHECK(state.cargo.at("bike_frame") == 1);
    CHECK(state.storage.at("lumen_quartz") == 5);
    CHECK(state.storage.at("engine_core") == 1);
    CHECK(state.discoveries.contains("grazer"));
}

TEST_CASE("gameplay: a save brings everything back") {
    GameState state;
    Rules rules(data(), state);
    rules.newGame(std::numeric_limits<u64>::max(), 3);
    repairScanner(rules);
    rules.use("core_engine");
    rules.rename("ferrite", "50% # [odd] = name, ok");
    state.ship.position = {1.0 / 3.0, -2e6, 3.5};
    state.ship.velocity = {1, 2, 3};
    state.ship.orientation = dquat(0.5, 0.5, 0.5, 0.5);
    state.ship.landed = true;
    state.ship.angularVelocity = {0.1, 0.2, 0.3};
    state.ship.throttle = 0.5;
    state.ship.gearDown = true;
    state.ship.assist = false;
    state.bike = {true, {5.0, -2e6, 0.25}, {0.0, 0.0, 1.0}};
    state.skyTime = 123456.75;
    state.ship.placed = true;
    state.ship.hull = 0.25;
    state.player = {true, {4, 5, 6}, 0.1, -0.2};
    state.heat = {2, 1.5};
    rules.advance(123.456);

    const std::string text = writeSave(state);
    auto back = readSave(text);
    REQUIRE_MESSAGE(back.ok(), (back.ok() ? "" : back.error()));
    CHECK(writeSave(*back) == text);
    CHECK(back->skyTime == state.skyTime);
    CHECK(back->bike.placed);
    CHECK(back->bike.position == state.bike.position);
    CHECK(back->bike.facing == state.bike.facing);
    CHECK(back->planetSeed == std::numeric_limits<u64>::max());
    CHECK(back->discoveries.at("ferrite").customName == "50% # [odd] = name, ok");
    CHECK(back->ship.position == state.ship.position);
    CHECK(back->storage == state.storage);
    CHECK(back->ship.gearDown);
    CHECK_FALSE(back->ship.assist);
    CHECK(back->ship.throttle == 0.5);
    CHECK(back->eventCounts == state.eventCounts);
    CHECK(back->radio == state.radio);

    // Loading neither repeats rewards nor loses the place in the story.
    Rules again(data(), *back);
    const i64 credits = back->credits;
    again.resume();
    CHECK(back->credits == credits);
    CHECK(back->completed == state.completed);
}

TEST_CASE("gameplay: damaged and newer saves never cost the good one") {
    const auto dir = std::filesystem::temp_directory_path() / "exodus_test_saves";
    std::filesystem::remove_all(dir);
    const std::string path = (dir / "slot1.sav").string();
    CHECK_FALSE(loadGame(path).ok());

    GameState state;
    state.credits = 100;
    REQUIRE(saveGame(path, state).ok());
    state.credits = 200;
    REQUIRE(saveGame(path, state).ok());
    CHECK(loadGame(path)->state.credits == 200);

    std::string damaged = *readTextFile(path);
    damaged.back() = 'x';
    REQUIRE(writeFileAtomic(path, damaged).ok());
    auto loaded = loadGame(path);
    REQUIRE(loaded.ok());
    CHECK(loaded->fromBackup);
    CHECK(loaded->state.credits == 100);
    CHECK(*readTextFile(path + ".damaged") == damaged);
    REQUIRE(saveGame(path, state).ok()); // the damaged file must not replace the backup
    CHECK(readSave(*readTextFile(path + ".bak"))->credits == 100);

    const std::string newer = "EXODUSSAVE 99 0000000000000000\nworld.seed = 1\n";
    REQUIRE(writeFileAtomic(path, newer).ok());
    CHECK_FALSE(loadGame(path).ok());
    CHECK_FALSE(saveGame(path, state).ok());
    CHECK(*readTextFile(path) == newer);
    std::filesystem::remove_all(dir);
}

TEST_CASE("gameplay: deposits depend only on the planet and the place") {
    const Meadow meadow;
    const dvec3 here = glm::normalize(dvec3(0.3, 0.5, 0.8));
    const auto wide = depositsNear(meadow, data(), here, 600.0);
    CHECK(wide.size() > 10);
    const auto narrow = depositsNear(meadow, data(), here, 300.0);
    CHECK(narrow.size() < wide.size());
    for (const Deposit& d : narrow) {
        const auto same = std::find_if(wide.begin(), wide.end(), [&](const Deposit& w) { return w.id == d.id; });
        REQUIRE(same != wide.end());
        CHECK(same->direction == d.direction);
    }
    // Looking from somewhere else finds the same deposits where the areas overlap, including across a cube edge.
    for (const dvec3 centre : {here, glm::normalize(dvec3(1.0, 0.2, 1.0))}) {
        const dvec3 moved = glm::normalize(centre + tangentFrame(centre).east * (100.0 / 1.5e6));
        const auto a = depositsNear(meadow, data(), centre, 400.0);
        const auto b = depositsNear(meadow, data(), moved, 400.0);
        for (const Deposit& d : a) {
            if (glm::length(d.direction - moved) * 1.5e6 > 400.0) continue;
            CHECK(std::any_of(b.begin(), b.end(), [&](const Deposit& o) { return o.id == d.id; }));
        }
    }
}

TEST_CASE("gameplay: a destroyed ship costs the cargo and never reloads as a wreck") {
    GameState state;
    Rules rules(data(), state);
    rules.newGame(7, 1);
    rules.collect(1, "ferrite");
    state.storage["lumen_quartz"] = 2;
    state.ship.placed = true;
    state.ship.hull = 0.0;
    CHECK_FALSE(readSave(writeSave(state))->ship.placed);
    rules.shipEvent(ShipEvent::Destroyed);
    CHECK(state.cargo.empty());
    CHECK(state.storage.at("lumen_quartz") == 2);
    CHECK(state.ship.hull == 1.0);
    CHECK_FALSE(state.ship.placed);
    CHECK(has(rules.takeNotices(), Notice::Type::ShipLost, ""));

    state.heat.level = 5;
    rules.resume();
    CHECK(state.heat.level == 3);
}

TEST_CASE("gameplay: how a faction treats the player follows their standing") {
    GameState state;
    Rules rules(data(), state);
    rules.newGame(7, 1);
    const auto offer = [&](const std::string& id, bool atShip) -> std::optional<Offer> {
        for (const Offer& o : rules.services(atShip))
            if (o.id == id) return o;
        return std::nullopt;
    };
    state.cargo["ferrite"] = 40;
    CHECK_FALSE(offer("haulers_sell_ferrite", false)); // only at the ship
    CHECK_FALSE(offer("cutters_favor", true)->refusal.empty()); // no quartz yet
    CHECK(rules.hunter().empty());
    REQUIRE(rules.buy("haulers_sell_ferrite", true));
    CHECK(state.credits == 400);
    CHECK(state.cargo["ferrite"] == 30);

    state.standing["haulers"] = 30; // trusted: a better price
    REQUIRE(rules.buy("haulers_sell_ferrite", true));
    CHECK(state.credits == 900);

    state.standing["haulers"] = -30; // distrusted: no trade, but a favour mends it
    CHECK_FALSE(rules.buy("haulers_sell_ferrite", true));
    REQUIRE(rules.buy("haulers_favor", true));
    CHECK(rules.standing("haulers") == Standing::Neutral);
    CHECK_FALSE(offer("haulers_favor", true));

    state.standing["cutters"] = -70;
    CHECK(rules.hunter() == "cutters");

    // Losing Heat for money, only while wanted and only from Cutters who will deal.
    CHECK_FALSE(offer("cutters_scrub", false));
    rules.alarm(2);
    state.credits = 2000;
    CHECK_FALSE(rules.buy("cutters_scrub", false));
    state.standing["cutters"] = 0;
    REQUIRE(rules.buy("cutters_scrub", false));
    CHECK(state.heat.level == 0);
    CHECK(state.credits == 500);
}

TEST_CASE("gameplay: jobs can be taken again and again, are paid at the ship, and survive a save") {
    GameState state;
    Rules rules(data(), state);
    rules.newGame(7, 1);
    CHECK_FALSE(rules.buy("job:haulers_records", true)); // not before the scanner works
    state.upgrades.insert("scanner_repaired");
    CHECK_FALSE(rules.buy("job:haulers_records", false)); // only at the ship
    for (int round = 1; round <= 2; ++round) {
        REQUIRE(rules.buy("job:haulers_records", true));
        CHECK_FALSE(rules.buy("job:firstborn_survey", true)); // one at a time
        rules.reportAtShip();
        CHECK(state.job == "haulers_records"); // nothing to hand in yet
        REQUIRE(rules.pullCrate());
        rules.ambushed(); // the crate is lost with the cargo
        CHECK(state.jobProgress == 0);
        REQUIRE(rules.pullCrate());
        const GameState loaded = readSave(writeSave(state)).value();
        CHECK(loaded.job == "haulers_records");
        CHECK(loaded.jobProgress == 1);
        rules.reportAtShip();
        CHECK(state.job.empty());
        CHECK(state.debt == 40000 - 500 * round);
    }
    CHECK(state.credits == 3000);

    REQUIRE(rules.buy("job:firstborn_survey", true));
    for (u64 i = 1; i <= 3; ++i) (void)rules.scan({"grazer", 100 + i, 5.0, dvec3(0, 0, 1)}, 60.0);
    CHECK(state.jobProgress == 3);
    rules.reportAtShip();
    CHECK(state.credits >= 3900);
    CHECK(state.job.empty());

    REQUIRE(rules.buy("cutters_debt", true));
    CHECK(state.debt == 38000);
}

namespace {
// The state after the story planet: the station answers, the debt stands.
void leftThePlanet(Rules& rules, GameState& state) {
    rules.newGame(7, 1);
    state.flags.insert("next_destination");
    state.completed.insert("leave");
}
std::string offerStarting(Rules& rules, const std::string& prefix) {
    for (const Offer& o : rules.stationOffers())
        if (o.id.starts_with(prefix)) return o.id;
    return {};
}
} // namespace

TEST_CASE("station: silent before the story allows it, and while the player is wanted") {
    GameState state;
    Rules rules(data(), state);
    rules.newGame(7, 1);
    CHECK(rules.stationOffers().empty());
    CHECK_FALSE(rules.stationBuy("station:pay"));
    leftThePlanet(rules, state);
    CHECK_FALSE(rules.stationOffers().empty());
    CHECK(rules.stationOffers().size() <= 9);
    rules.alarm(1);
    CHECK(rules.stationOffers().empty());
}

TEST_CASE("station: selling takes the cargo, pays, and a glut lowers the price") {
    GameState state;
    Rules rules(data(), state);
    leftThePlanet(rules, state);
    CHECK_FALSE(rules.stationBuy("station:sell:ferrite")); // nothing to sell
    state.storage["ferrite"] = 30;
    const i64 first = rules.price("ferrite");
    CHECK(first >= 45 * 75 / 100);
    CHECK(first <= 45 * 125 / 100);
    REQUIRE(rules.stationBuy("station:sell:ferrite"));
    CHECK(state.credits == first * 10);
    CHECK(rules.count("ferrite") == 20);
    CHECK(rules.price("ferrite") < first);
    state.playTime += data().station.marketSeconds; // the market moves on and forgets the glut
    (void)rules.stationOffers();
    CHECK(state.sold.empty());
}

TEST_CASE("station: a delivery contract is handed in once, and used up for the period") {
    GameState state;
    Rules rules(data(), state);
    leftThePlanet(rules, state);
    state.contract.clear();
    // Find a period whose board has a delivery on it.
    std::string take;
    for (int period = 0; period < 50 && take.empty(); ++period) {
        state.playTime = period * data().station.marketSeconds;
        for (const Offer& o : rules.stationOffers())
            if (o.id.starts_with("station:take:") &&
                data().contracts.at(o.id.substr(13)).goal == Contract::Goal::Deliver)
                take = o.id;
    }
    REQUIRE(!take.empty());
    REQUIRE(rules.stationBuy(take));
    const Contract& c = data().contracts.at(state.contract);
    CHECK_FALSE(rules.stationBuy("station:turnin")); // nothing to hand in yet
    state.storage[c.target] = c.count * state.contractSize;
    CHECK(rules.contractText().ends_with("hand it in at Kestrel Relay"));
    const i64 debt = state.debt, credits = state.credits;
    REQUIRE(rules.stationBuy("station:turnin"));
    CHECK(rules.count(c.target) == 0);
    CHECK((state.credits > credits || state.debt < debt));
    CHECK(state.contract.empty());
    CHECK_FALSE(rules.stationBuy(take));
}

TEST_CASE("station: a survey contract counts only new scans of its kind") {
    GameState state;
    Rules rules(data(), state);
    leftThePlanet(rules, state);
    state.contract = "ground_survey";
    state.contractSize = 1;
    scanFully(rules, "grazer", 100);
    CHECK(state.contractProgress == 0);
    for (u64 i = 200; i < 205; ++i) scanFully(rules, "ferrite", i);
    scanFully(rules, "ferrite", 200);
    CHECK(state.contractProgress == 5);
    REQUIRE(rules.stationBuy("station:turnin"));
    CHECK(state.credits >= 700);
}

TEST_CASE("station: paying the last of the debt finishes the objective and frees the player") {
    GameState state;
    Rules rules(data(), state);
    leftThePlanet(rules, state);
    CHECK(state.debt == 40000);
    state.credits = 1000;
    REQUIRE(rules.stationBuy("station:pay"));
    CHECK(state.debt == 39000);
    CHECK(state.credits == 0);
    CHECK_FALSE(rules.stationBuy("station:pay"));
    state.credits = 50000;
    const i64 cutters = state.standing["cutters"];
    REQUIRE(rules.stationBuy("station:payall"));
    CHECK(state.debt == 0);
    CHECK(state.credits == 11000);
    CHECK(state.standing["cutters"] == cutters + 30);
    CHECK(state.completed.contains("pay_debt"));
    CHECK(offerStarting(rules, "station:pay").empty());
}

TEST_CASE("shipyard: a ship costs credits and willing sellers, and changes the hold") {
    GameState state;
    Rules rules(data(), state);
    rules.newGame(7, 1);
    leftThePlanet(rules, state);
    CHECK(rules.cargoCapacity() == data().tuning.cargoCapacity);
    REQUIRE(rules.stationBuy("station:yard"));
    CHECK_FALSE(rules.stationBuy("station:ship:mule")); // no money
    state.credits = 40000;
    CHECK_FALSE(rules.stationBuy("station:ship:dart")); // the Cutters do not deal with a debtor they distrust
    REQUIRE(rules.stationBuy("station:ship:mule"));
    CHECK(state.credits == 28000);
    CHECK(rules.cargoCapacity() == 240);

    // The old ship is still owned; going back costs nothing, but what is carried has to fit.
    state.cargo["ferrite"] = 100; // 200 of bulk
    CHECK_FALSE(rules.stationBuy("station:ship:kite"));
    state.cargo.clear();
    REQUIRE(rules.stationBuy("station:ship:kite"));
    CHECK(state.hullType.empty());
    REQUIRE(rules.stationBuy("station:ship:mule"));
    CHECK(state.credits == 28000);

    auto loaded = readSave(writeSave(state));
    REQUIRE(loaded.ok());
    CHECK(loaded->hullType == "mule");
    CHECK(loaded->ownedShips.contains("mule"));

    rules.closeShipyard();
    CHECK_FALSE(rules.stationBuy("station:ship:kite")); // only from the shipyard's list
    CHECK(rules.stationOffers().size() <= 9);
}

TEST_CASE("crew: each joins for their own price once the debt is paid, and helps") {
    GameState state;
    Rules rules(data(), state);
    leftThePlanet(rules, state);
    const Scannable& mineral = data().scannables.at("ferrite");
    const f64 range = rules.scanRange(mineral);
    const i64 hold = rules.cargoCapacity();
    REQUIRE(rules.stationBuy("station:yard"));
    CHECK_FALSE(rules.stationBuy("station:crew:brann")); // still in debt
    state.debt = 0;
    CHECK_FALSE(rules.stationBuy("station:crew:vey")); // the Cutters still distrust the player

    REQUIRE(rules.stationBuy("station:crew:brann")); // asks
    CHECK(state.crew.empty());
    CHECK(state.radio.back() == "brann_asks");
    state.cargo["lumen_quartz"] = 20;
    REQUIRE(rules.stationBuy("station:crew:brann"));
    CHECK(state.crew.contains("brann"));
    CHECK(state.cargo["lumen_quartz"] == 5);
    CHECK(rules.cargoCapacity() == hold + 40);
    CHECK_FALSE(rules.stationBuy("station:crew:brann"));

    state.discoveries["grazer"].count = 20;
    REQUIRE(data().scannables.at("grazer").kind == "creature");
    REQUIRE(rules.stationBuy("station:crew:nim"));
    CHECK(rules.scanRange(mineral) == doctest::Approx(1.5 * range));
    state.cargo["ferrite"] = 30;
    REQUIRE(rules.stationBuy("station:crew:oza"));
    CHECK(rules.crewSpeed() == doctest::Approx(1.15));
    state.standing["cutters"] = 0;
    state.credits = 6000;
    REQUIRE(rules.stationBuy("station:crew:vey"));
    CHECK(state.credits == 1000);

    auto loaded = readSave(writeSave(state));
    REQUIRE(loaded.ok());
    CHECK(loaded->crew.size() == 4);
    CHECK(rules.stationOffers().size() <= 9);
}

TEST_CASE("station: the market and a contract survive a save") {
    GameState state;
    state.marketPeriod = 3;
    state.sold["ferrite"] = 20;
    state.contractsDone = {"hull_plates", "herd_count"};
    state.contract = "herd_count";
    state.contractSize = 3;
    state.contractProgress = 2;
    auto back = readSave(writeSave(state));
    REQUIRE(back.ok());
    CHECK(back->marketPeriod == 3);
    CHECK(back->sold == state.sold);
    CHECK(back->contractsDone == state.contractsDone);
    CHECK(back->contract == "herd_count");
    CHECK(back->contractSize == 3);
    CHECK(back->contractProgress == 2);
}

TEST_CASE("the moon and the desert have their own minerals, and the board asks for them") {
    for (int i = 0; i < static_cast<int>(std::size(kMoonBiomeNames)); ++i)
        CHECK(std::string(kMoonBiomeNames[i]) == planet::kCraterBiomeNames[i]);
    for (int i = 0; i < static_cast<int>(std::size(kDesertBiomeNames)); ++i)
        CHECK(std::string(kDesertBiomeNames[i]) == planet::kDesertBiomeNames[i]);

    PlanetDesc ball;
    ball.radius = 400'000.0;
    ball.maxElevation = 4000.0;
    ball.minElevation = -4000.0;
    ball.hasOcean = false;
    const planet::CraterSurface moon(ball);
    const planet::DesertSurface desert(ball);
    const auto found = [&](const PlanetSurface& surface, const std::string& world) {
        std::set<std::string> kinds;
        for (int i = 0; i < 4; ++i) {
            const dvec3 at = glm::normalize(dvec3(1.0, 0.31 * i, 0.17)) * ball.radius;
            for (const Deposit& d : depositsNear(surface, data(), at, 600.0, world)) kinds.insert(d.scannable);
        }
        return kinds;
    };
    const planet::IceSurface ice(ball);
    for (const std::string& kind : found(ice, "ice")) CHECK(data().scannables.at(kind).world == "ice");
    CHECK(found(ice, "ice").contains("clathrate"));
    CHECK(data().offWorld("clathrate"));
    for (const std::string& kind : found(moon, "moon")) CHECK(data().scannables.at(kind).world == "moon");
    for (const std::string& kind : found(desert, "desert")) CHECK(data().scannables.at(kind).world == "desert");
    CHECK(found(moon, "moon").contains("ilmenite"));
    CHECK(found(desert, "desert").contains("sunstone"));
    CHECK(data().offWorld("ilmenite"));
    CHECK_FALSE(data().offWorld("ferrite"));

    GameState state;
    Rules rules(data(), state);
    rules.newGame(7, 1);
    state.flags.insert("next_destination");
    for (i64 period = 0; period < 6; ++period) {
        state.playTime = static_cast<f64>(period) * data().station.marketSeconds;
        const auto offers = rules.stationOffers();
        static constexpr const char* kTurns[] = {"moon_ore", "sun_stones", "white_fire"};
        const std::string expected = std::string("station:take:") + kTurns[period % 3];
        CHECK(std::any_of(offers.begin(), offers.end(), [&](const Offer& o) { return o.id == expected; }));
        CHECK(std::none_of(offers.begin(), offers.end(), [](const Offer& o) { return o.id == "station:sell:ilmenite"; }));
        CHECK(offers.size() <= 9);
    }
    state.cargo["ilmenite"] = 9;
    REQUIRE(rules.stationBuy("station:sell:ilmenite"));
    CHECK(rules.count("ilmenite") == 4);
}
