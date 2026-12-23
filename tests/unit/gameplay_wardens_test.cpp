#include "gameplay/session.h"

#include <doctest.h>

using namespace exo;
using namespace exo::gameplay;

namespace {
constexpr f64 kRadius = 100000.0;

class Flat final : public PlanetSurface {
public:
    Flat() {
        m_desc.radius = kRadius;
        m_desc.seed = Seed{1};
    }
    const PlanetDesc& desc() const override { return m_desc; }
    f64 elevation(const dvec3&, f64) const override { return 10.0; }
    SurfaceSample sample(const dvec3&, f64) const override {
        SurfaceSample s;
        s.elevation = 10.0;
        return s;
    }

private:
    PlanetDesc m_desc;
};

// A point `north` and `east` metres from where the warden stands, `up` metres above the ground.
dvec3 at(f64 north, f64 east = 0.0, f64 up = 1.7) {
    const TangentFrame t = tangentFrame(dvec3(1, 0, 0));
    return glm::normalize(dvec3(kRadius, 0, 0) + t.north * north + t.east * east) * (kRadius + 10.0 + up);
}

struct Guarded {
    Content content;
    Flat surface;
    GameState state;
    Rules rules{content, state};
    Wardens wardens{content, surface};

    Guarded() {
        auto loaded = Content::load(EXO_GAME_DATA_DIR);
        REQUIRE(loaded.ok());
        content = *loaded;
        rules.newGame(1, 1);
        wardens.place({at(0, 0, 0)}, {});
    }
    void run(const dvec3& eye, f64 seconds, bool exposed = true) {
        for (int i = 0; i < static_cast<int>(seconds * 20); ++i) wardens.update(rules, eye, exposed, false, 0.05);
    }
    [[nodiscard]] i64 heat() const { return state.heat.level; }
    // The warden sweeps; this asks only about one looking due north.
    [[nodiscard]] bool sees(const dvec3& eye) const {
        Warden w = wardens.all().front();
        w.facing = tangentFrame(glm::normalize(w.position)).north;
        return wardens.canSee(w, eye);
    }
};
} // namespace

TEST_CASE("wardens: they see ahead, close by, and not through a hull") {
    Guarded g;
    CHECK(g.sees(at(20)));
    CHECK_FALSE(g.sees(at(-20))); // behind it
    CHECK_FALSE(g.sees(at(60)));  // too far
    CHECK(g.sees(at(-4)));        // near enough to be noticed from any side
    g.wardens.place({at(0, 0, 0)}, {{at(10, 0, 0), 3.0, 8.0}});
    CHECK_FALSE(g.sees(at(20)));
}

TEST_CASE("wardens: a moment in view raises Heat, and hiding in the ship never does") {
    Guarded g;
    g.run(at(4), 5.0, false);
    CHECK(g.heat() == 0);
    g.run(at(4), 0.5);
    CHECK(g.heat() == 0); // not noticed yet
    CHECK(g.wardens.suspicion() > 0.0);
    g.run(at(4), 1.5);
    CHECK(g.heat() == 1);
}

TEST_CASE("wardens: a player who stays is caught and loses what they carry") {
    Guarded g;
    g.state.cargo["ferrite"] = 5;
    g.run(at(5), 20.0);
    CHECK(g.state.cargo.empty());
    bool caught = false;
    for (const Notice& n : g.rules.takeNotices()) caught = caught || n.type == Notice::Type::Caught;
    CHECK(caught);
}

TEST_CASE("wardens: getting away loses the Heat, and they go back to their posts") {
    Guarded g;
    g.state.cargo["ferrite"] = 5;
    g.run(at(5), 2.0);
    REQUIRE(g.heat() == 1);
    g.run(at(-200), 60.0);
    CHECK(g.heat() == 0);
    CHECK(g.state.cargo.at("ferrite") == 5);
    CHECK(g.wardens.all().front().mode == Warden::Mode::Watching);
}
