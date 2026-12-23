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
