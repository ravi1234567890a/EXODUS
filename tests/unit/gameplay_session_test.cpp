#include "gameplay/session.h"

#include <doctest.h>

#include <filesystem>

using namespace exo;
using namespace exo::gameplay;

namespace {

// Flat grassland everywhere.
class Field final : public PlanetSurface {
public:
    Field() { m_desc.seed = {11}, m_desc.radius = 1.5e6, m_desc.maxElevation = 100, m_desc.minElevation = -100; }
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

// Standing 3 m from a deposit, eyes 2 m up, looking at it.
PlayerView lookingAt(const Field& field, const Deposit& d) {
    const dvec3 point = d.direction * (field.desc().radius + 10.5);
    const TangentFrame t = tangentFrame(d.direction);
    PlayerView v;
    v.position = glm::normalize(point - t.north * 3.0) * (field.desc().radius + 12.0);
    v.forward = glm::normalize(point - v.position);
    return v;
}

} // namespace

TEST_CASE("session: the first repair can be played from landing to save and load") {
    auto content = Content::load(EXO_GAME_DATA_DIR);
    REQUIRE(content.ok());
    const Field field;
    const auto dir = std::filesystem::temp_directory_path() / "exodus_test_session";
    std::filesystem::remove_all(dir);
    Session game(*content, field, 2, (dir / "slot.sav").string());
    CHECK(game.rules().state().completed.empty());

    PlayerView above;
    above.position = dvec3(field.desc().radius + 3000.0, 0.0, 0.0);
    above.forward = dvec3(-1, 0, 0);
    game.update(above, {}, 0.1);
    CHECK(game.nearby().empty()); // too high to matter
    above.position.x = field.desc().radius + 12.0;
    game.update(above, {}, 0.1);
    CHECK(game.rules().state().completed.contains("go_to_ground"));
    REQUIRE(!game.nearby().empty());

    // Walk from deposit to deposit, as a player would, until the scanner can be repaired.
    dvec3 centre(1, 0, 0);
    PlayerView view;
    for (int step = 0; step < 400 && !game.rules().state().upgrades.contains("scanner_repaired"); ++step) {
        if (game.nearby().empty()) {
            centre = glm::normalize(centre + dvec3(0, 500.0 / field.desc().radius, 0));
            view.position = centre * (field.desc().radius + 12.0);
            game.update(view, {}, 0.1);
            continue;
        }
        const Deposit d = game.nearby().front();
        view = lookingAt(field, d);
        for (int i = 0; i < 30; ++i) game.update(view, {true, false, false}, 0.1);
        REQUIRE(game.target() != nullptr);
        CHECK(game.canCollect());
        game.update(view, {false, true, false}, 0.1);
        game.update(view, {false, false, true}, 0.1);
    }
    CHECK(game.rules().state().completed.contains("fix_scanner"));

    // The three wrecks, then the core goes into the ship and the ship into orbit: the story can be finished.
    const dvec3 ground(field.desc().radius + 12.0, 0.0, 0.0);
    std::vector<Landmark> marks;
    const char* things[] = {"bow_manifest", "habitat_recorder", "core_engine"};
    for (int i = 0; i < 3; ++i)
        marks.push_back({"site", "", 100u + static_cast<u64>(i), {}, things[i], ground + dvec3(0, 0, 2000.0 * i)});
    game.setLandmarks(marks);
    for (const Landmark& mark : marks) {
        PlayerView at;
        at.position = mark.usePoint - dvec3(0, 0, 3.0);
        at.forward = dvec3(0, 0, 1);
        game.update(at, {false, false, false, true}, 0.1);
    }
    CHECK(game.rules().state().completed.contains("core"));
    game.shipEvent(ShipEvent::ReachedOrbit); // without the core fitted, this does not count
    CHECK_FALSE(game.rules().state().completed.contains("leave"));
    game.update(view, {false, false, true}, 0.1);
    CHECK(game.rules().state().upgrades.contains("engine_core"));
    game.shipEvent(ShipEvent::ReachedOrbit);
    CHECK(game.rules().state().completed.contains("leave"));
    REQUIRE(game.rules().state().offered.contains("records_bid"));
    game.choose("records_bid", content->choices.at("records_bid").options.front().id);
    CHECK(game.rules().state().chosen.contains("records_bid"));

    const GameState before = game.rules().state();
    REQUIRE(game.save().ok());
    game.newGame();
    CHECK(game.rules().state().completed.empty());
    auto loaded = game.load();
    REQUIRE(loaded.ok());
    CHECK(loaded->position == view.position);
    CHECK(game.rules().state().completed == before.completed);
    CHECK(game.rules().state().collected == before.collected);
    game.update(*loaded, {}, 0.1);
    for (const Deposit& d : game.nearby()) CHECK_FALSE(before.collected.contains(d.id));
    std::filesystem::remove_all(dir);
}

TEST_CASE("session: a save from before the landing area moved is brought there with its ship") {
    auto content = Content::load(EXO_GAME_DATA_DIR);
    REQUIRE(content.ok());
    const Field field;
    const auto dir = std::filesystem::temp_directory_path() / "exodus_test_moved";
    std::filesystem::remove_all(dir);
    const std::string path = (dir / "slot.sav").string();
    PlayerView there;
    there.position = dvec3(field.desc().radius + 12.0, 0.0, 0.0);
    Session before(*content, field, 3, path);
    ShipRecord ship;
    ship.position = there.position;
    ship.placed = true;
    before.reportShip(ship);
    before.update(there, {}, 0.1);
    REQUIRE(before.save().ok());

    const dvec3 home(0.0, 0.0, field.desc().radius + 40.0);
    Session now(*content, field, 4, path);
    now.setHome(home);
    auto loaded = now.load();
    REQUIRE(loaded.ok());
    CHECK(loaded->position == home);
    CHECK_FALSE(loaded->onFoot);
    CHECK_FALSE(now.rules().state().ship.placed);
    CHECK(now.rules().state().completed == before.rules().state().completed);

    // Saved again, it stays where the player leaves it.
    PlayerView walked;
    walked.position = home + dvec3(30.0, 0.0, 0.0);
    now.update(walked, {}, 0.1);
    REQUIRE(now.save().ok());
    auto again = now.load();
    REQUIRE(again.ok());
    CHECK(again->position == walked.position);
    std::filesystem::remove_all(dir);
}

TEST_CASE("session: an animal in the scanner is scanned ahead of the mineral behind it") {
    auto content = Content::load(EXO_GAME_DATA_DIR);
    REQUIRE(content.ok());
    const Field field;
    Session game(*content, field, 2, "unused.sav");
    CHECK(game.creatureRange() == content->scannables.at("grazer").range);

    PlayerView view;
    view.position = dvec3(field.desc().radius + 12.0, 0.0, 0.0);
    game.update(view, {}, 0.1);
    REQUIRE(!game.nearby().empty());
    view = lookingAt(field, game.nearby().front());

    const ScanTarget grazer{"grazer", 42, 2.0, dvec3(1, 0, 0)};
    for (int i = 0; i < 40; ++i) game.update(view, {true, false, false}, 0.1, grazer);
    CHECK(game.target() == nullptr);
    CHECK(game.rules().state().discoveries.contains("grazer"));
    CHECK(game.rules().state().scanned.contains(42));
    REQUIRE(game.creature().has_value());
    CHECK(game.prompt().find(game.rules().nameOf("grazer")) == 0);

    // One behind the mineral, or out of the scanner's reach, leaves the mineral targeted.
    game.update(view, {}, 0.1, ScanTarget{"grazer", 43, 20.0, dvec3(1, 0, 0)});
    CHECK_FALSE(game.creature().has_value());
    CHECK(game.target() != nullptr);
    game.update(view, {}, 0.1, ScanTarget{"grazer", 44, 500.0, dvec3(1, 0, 0)});
    CHECK_FALSE(game.creature().has_value());
}

TEST_CASE("session: the wrecks can be scanned and used, and the core gets the player to orbit") {
    auto content = Content::load(EXO_GAME_DATA_DIR);
    REQUIRE(content.ok());
    const Field field;
    Session game(*content, field, 2, "unused.sav");
    game.useShip();
    const dvec3 ground(field.desc().radius + 12.0, 0.0, 0.0);
    std::vector<Landmark> marks;
    const char* things[] = {"bow_manifest", "habitat_recorder", "core_engine"};
    for (int i = 0; i < 3; ++i) // two kilometres apart along the z axis
        marks.push_back({"site", "meridian_wreck", 100u + static_cast<u64>(i), ground + dvec3(30, 0, 2000.0 * i),
                         things[i], ground + dvec3(0, 0, 2000.0 * i)});
    game.setLandmarks(marks);

    PlayerView view;
    view.position = ground - dvec3(0, 0, 20.0);
    view.forward = glm::normalize(marks[0].scanPoint - view.position);
    for (int i = 0; i < 40; ++i) game.update(view, {true}, 0.1);
    CHECK(game.rules().state().discoveries.contains("meridian_wreck"));
    CHECK(game.usable() == nullptr); // too far

    for (int i = 0; i < 3; ++i) {
        view.position = marks[static_cast<size_t>(i)].usePoint - dvec3(0, 0, 3.0);
        view.forward = dvec3(0, 0, 1);
        game.update(view, {}, 0.1);
        REQUIRE(game.usable() != nullptr);
        CHECK(game.prompt().find("[V]") != std::string::npos);
        game.update(view, {false, false, false, true}, 0.1);
        CHECK(game.usable() == nullptr); // once only
    }
    CHECK(game.rules().state().upgrades.contains("cold_suit"));

    CHECK(game.rules().state().flags.contains("recording_core"));
    CHECK(game.rules().count("engine_core") == 1);
}

TEST_CASE("gameplay session: a salvage job's crate is pulled at its wreck and paid at the ship") {
    auto content = Content::load(EXO_GAME_DATA_DIR);
    REQUIRE(content.ok());
    Field field;
    const dvec3 ground(field.desc().radius + 12.0, 0.0, 0.0);
    const auto dir = std::filesystem::temp_directory_path() / "exodus_job_test";
    std::filesystem::create_directories(dir);
    const std::string path = (dir / "job.sav").string();
    GameState taken;
    taken.planetSeed = field.desc().seed.value;
    taken.job = "haulers_records";
    taken.upgrades.insert("scanner_repaired");
    taken.used.insert("bow_manifest");
    REQUIRE(saveGame(path, taken).ok());

    Session game(*content, field, 2, path);
    game.useShip();
    REQUIRE(game.load().ok());
    game.setLandmarks({{"bow", "", 1, {}, "bow_manifest", ground + dvec3(0, 0, 3)}});
    PlayerView view;
    view.position = ground;
    view.forward = dvec3(0, 0, 1);
    game.update(view, {}, 0.1);
    CHECK(game.crateInReach());
    CHECK(game.prompt().find("salvage crate") != std::string::npos);
    game.update(view, {false, false, false, true}, 0.1);
    CHECK(game.rules().state().jobProgress == 1);
    CHECK(game.rules().state().credits == 0); // not until it is brought home

    ShipRecord ship;
    ship.placed = ship.landed = true;
    ship.position = ground + dvec3(0, 0, 5);
    game.reportShip(ship);
    game.update(view, {}, 0.1);
    CHECK(game.rules().state().job.empty());
    CHECK(game.rules().state().credits == 1500);
    std::filesystem::remove_all(dir);
}

TEST_CASE("session: with a ship in the game, repairs are made beside it") {
    auto content = Content::load(EXO_GAME_DATA_DIR);
    REQUIRE(content.ok());
    const Field field;
    Session game(*content, field, 2, "unused.sav");
    game.useShip();
    PlayerView view;
    view.position = dvec3(field.desc().radius + 12.0, 0.0, 0.0);
    CHECK_FALSE(game.atShip()); // no ship reported yet

    ShipRecord ship;
    ship.placed = true;
    ship.position = view.position + dvec3(0.0, Session::kShipReach + 1.0, 0.0);
    game.reportShip(ship);
    game.update(view, {}, 0.1);
    CHECK_FALSE(game.atShip());
    ship.position = view.position + dvec3(0.0, Session::kShipReach - 1.0, 0.0);
    game.reportShip(ship);
    CHECK(game.atShip());
}

TEST_CASE("session: standing and the wanted level are on screen and survive a save") {
    auto content = Content::load(EXO_GAME_DATA_DIR);
    REQUIRE(content.ok());
    const Field field;
    const auto dir = std::filesystem::temp_directory_path() / "exodus_test_wanted";
    std::filesystem::remove_all(dir);
    Session game(*content, field, 2, (dir / "slot.sav").string());
    CHECK(game.factionLines().size() == 3);
    CHECK(game.factionLines().front() == "Cutters: Distrusted");
    CHECK(game.wantedLine().empty());

    // Pulling the core sets off the alarm.
    PlayerView view;
    view.position = dvec3(field.desc().radius + 12.0, 0.0, 0.0);
    view.forward = dvec3(0, 0, 1);
    game.setLandmarks({{"core", "", 1, {}, "core_engine", view.position + dvec3(0, 0, 3)}});
    game.update(view, {false, false, false, true}, 0.1);
    CHECK(game.rules().state().heat.level == 3);
    CHECK(game.wantedLine().starts_with("WANTED, Heat 3"));

    REQUIRE(game.save().ok());
    game.newGame();
    CHECK(game.wantedLine().empty());
    REQUIRE(game.load().ok());
    CHECK(game.rules().state().heat.level == 3);
    std::filesystem::remove_all(dir);
}

TEST_CASE("session: the station answers on the number keys only when flying above the atmosphere") {
    auto content = Content::load(EXO_GAME_DATA_DIR);
    REQUIRE(content.ok());
    content->station.opens.clear(); // the story is tested elsewhere
    class Airy final : public PlanetSurface {
    public:
        Airy() { m_desc = Field().desc(), m_desc.atmosphereHeight = 60000.0; }
        const PlanetDesc& desc() const override { return m_desc; }
        f64 elevation(const dvec3&, f64) const override { return 10.0; }
        SurfaceSample sample(const dvec3&, f64) const override { return {}; }
        void airless() { m_desc.atmosphereHeight = 0.0; }

    private:
        PlanetDesc m_desc;
    } world;
    Session game(*content, world, 2, "unused.sav");
    const auto hasStation = [&] {
        for (const Offer& o : game.services())
            if (o.id.starts_with("station:")) return true;
        return false;
    };
    PlayerView view;
    view.onFoot = false;
    view.flying = true;
    view.position = dvec3(world.desc().radius + 30000.0, 0.0, 0.0);
    game.update(view, {}, 0.1);
    CHECK_FALSE(hasStation());
    view.position.x = world.desc().radius + 90000.0;
    game.update(view, {}, 0.1);
    CHECK(hasStation());
    world.airless();
    view.position.x = world.desc().radius + 100.0; // skimming a moon is not orbit
    game.update(view, {}, 0.1);
    CHECK_FALSE(hasStation());
    view.position.x = world.desc().radius + 30000.0;
    game.update(view, {}, 0.1);
    CHECK(hasStation());
    view.flying = false; // a free camera up there is not the ship
    game.update(view, {}, 0.1);
    CHECK_FALSE(hasStation());
}
