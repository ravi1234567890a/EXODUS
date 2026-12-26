#include "ecosystem/body.h"
#include "planet/earthlike.h"

#include <doctest.h>

#include <cmath>
#include <filesystem>
#include <set>

using namespace exo;
using namespace exo::ecosystem;

namespace {

// Ground of one biome, level unless `waterEast` puts a sea east of the prime meridian.
class Plain final : public PlanetSurface {
public:
    Plain() {
        m_desc.seed = Seed{5};
        m_desc.radius = 1.5e6;
    }
    const PlanetDesc& desc() const override { return m_desc; }
    f64 elevation(const dvec3& d, f64) const override { return waterEast && d.x * m_desc.radius > 5.0 ? -10.0 : 10.0; }
    SurfaceSample sample(const dvec3& d, f64 w) const override {
        SurfaceSample s;
        s.elevation = elevation(d, w);
        s.biomes[0] = static_cast<u8>(planet::Biome::Grassland);
        return s;
    }
    bool waterEast = false;

private:
    PlanetDesc m_desc;
};

Bestiary shipped() {
    const auto path = std::filesystem::path(__FILE__).parent_path() / "../../assets/ecosystem/earthlike.creatures";
    auto bestiary = Bestiary::load(path.string());
    REQUIRE_MESSAGE(bestiary.ok(), (bestiary.ok() ? std::string() : bestiary.error()));
    return *bestiary;
}

// Shipped species, but none living wild: tests place their own.
Bestiary bare() {
    Bestiary b = shipped();
    for (Species& s : b.species) s.density = 1e-12;
    return b;
}

const dvec3 kSpot(0, 0, 1);
const Sky kDay{dvec3(0, 0, 1), false};
const Sky kNight{dvec3(0, 0, -1), false};

dvec3 at(f64 east, f64 height = 11.8) { // metres from kSpot
    return glm::normalize(dvec3(east / 1.5e6, 0, 1)) * (1.5e6 + height);
}

void run(Ecosystem& e, f64 seconds, const Observer& observer, const Sky& sky) {
    for (int i = 0; i < static_cast<int>(seconds * 10); ++i) e.update(0.1, observer, sky);
}

f64 nearest(const Ecosystem& e, const dvec3& to) {
    f64 best = 1e9;
    for (const Animal& a : e.animals()) best = std::min(best, glm::distance(a.position, to));
    return best;
}

} // namespace

TEST_CASE("the shipped creatures match what gameplay can scan") {
    const Bestiary b = shipped();
    REQUIRE(b.species.size() == 3);
    for (const char* name : {"grazer", "burrower", "night_stalker"}) CHECK(b.find(name));
}

TEST_CASE("creature files with mistakes are refused") {
    const auto bad = [](const char* text) { return !Bestiary::parse(*Config::parse(text)).ok(); };
    CHECK(bad(""));
    CHECK(bad("[species.a]\nbody = fish\ndensity = 1\nbiomes = rock:1\n"));
    CHECK(bad("[species.a]\nbody = grazer\ndensity = 1\nbiomes = sea:1\n"));
    CHECK(bad("[species.a]\nbody = grazer\ndensity = 1\nbiomes = rock:1\nwings = 2\n"));
    CHECK(bad("[species.a]\nbody = grazer\ndensity = 1\nbiomes = rock:1\ngroup = 3 2\n"));
    CHECK_FALSE(bad("[species.a]\nbody = grazer\ndensity = 1\nbiomes = rock:1\n"));
}

TEST_CASE("the same planet has the same animals on every visit") {
    const planet::EarthlikeSurface surface({.seed = Seed{7}});
    const Bestiary b = shipped();
    size_t groups = 0;
    std::set<u64> ids;
    for (u32 x = 0; x < 40; ++x)
        for (u32 y = 0; y < 40; ++y) {
            const PatchId cell{4, b.level, 1000 + x * 50, 1000 + y * 50};
            const auto first = populate(surface, b, cell), again = populate(surface, b, cell);
            REQUIRE(first.size() == again.size());
            for (size_t i = 0; i < first.size(); ++i) {
                CHECK(first[i].id == again[i].id);
                CHECK(first[i].home == again[i].home);
                CHECK(surface.sample(first[i].home, 1.0).elevation > surface.desc().seaLevel);
                for (u32 k = 0; k < first[i].size; ++k) CHECK(ids.insert(animalId(first[i].id, k)).second);
            }
            groups += first.size();
        }
    CHECK(groups > 100);
}

TEST_CASE("wild animals appear around the player and go when the player leaves") {
    const Plain plain;
    Ecosystem e(plain, shipped());
    e.update(0.1, {at(0)}, kDay);
    CHECK(e.animals().size() > 10);
    for (const Animal& a : e.animals()) CHECK(glm::length(a.position) == doctest::Approx(1.5e6 + 10.0));
    e.update(0.1, {at(0, 50000.0)}, kDay);
    CHECK(e.animals().empty());
}

TEST_CASE("a herd grazes by day, keeps together and runs from someone close") {
    const Plain plain;
    Ecosystem e(plain, bare());
    REQUIRE(e.addGroup("grazer", at(0), 8));
    const Observer far{at(200)};
    run(e, 120, far, kDay);
    REQUIRE(e.animals().size() == 8);
    std::set<State> states;
    for (const Animal& a : e.animals()) {
        states.insert(a.state);
        CHECK(glm::distance(a.position, at(0, 10)) < 100);
    }
    CHECK(states.count(State::Flee) == 0);
    CHECK(states.count(State::Sleep) == 0);
    for (const Animal& a : e.animals())
        for (const Animal& other : e.animals())
            if (a.id < other.id) CHECK(glm::distance(a.position, other.position) > 0.6);

    // Walk up to one of them.
    const dvec3 victim = e.animals()[0].position;
    const Observer close{victim + glm::normalize(victim) * 1.8};
    run(e, 4, close, kDay);
    for (const Animal& a : e.animals()) CHECK(a.state == State::Flee);
    CHECK(nearest(e, close.position) > 10);
    bool alarmed = false;
    for (const Event& event : e.takeEvents()) alarmed |= event.type == Event::Type::Alarm;
    CHECK(alarmed);
}

TEST_CASE("a herd sleeps at night") {
    const Plain plain;
    Ecosystem e(plain, bare());
    e.addGroup("grazer", at(0), 5);
    run(e, 2, {at(200)}, kNight);
    for (const Animal& a : e.animals()) CHECK(a.state == State::Sleep);
}

TEST_CASE("burrowers dig in when approached and come out again") {
    const Plain plain;
    Ecosystem e(plain, bare());
    e.addGroup("burrower", at(0), 3);
    run(e, 1, {at(100)}, kDay);
    REQUIRE(e.animals().size() == 3);
    Sighting seen;
    const dvec3 eye = at(20);
    CHECK(e.spot(eye, e.animals()[0].position - eye, 25, 0.1, seen));
    run(e, 3, {at(2)}, kDay);
    for (const Animal& a : e.animals()) {
        CHECK(a.state == State::Hidden);
        CHECK(a.dug == doctest::Approx(1.0));
    }
    CHECK_FALSE(e.spot(eye, e.animals()[0].position - eye, 25, 0.1, seen));
    run(e, 10, {at(100)}, kDay);
    for (const Animal& a : e.animals()) CHECK(a.state != State::Hidden);
}

TEST_CASE("the scanner keeps the animal it is scanning while that animal is in view") {
    const Plain plain;
    Ecosystem e(plain, bare());
    e.addGroup("grazer", at(0), 6);
    run(e, 1, {at(200)}, kDay);
    REQUIRE(e.animals().size() == 6);
    const dvec3 eye = at(0, 40.0);
    const dvec3 aim = e.animals()[0].position - eye;
    Sighting best, kept;
    REQUIRE(e.spot(eye, aim, 100, 0.5, best));
    const u64 other = e.animals()[best.instance == e.animals()[1].id ? 2 : 1].id;
    REQUIRE(e.spot(eye, aim, 100, 0.5, kept, other));
    CHECK(kept.instance == other);
    // Out of range or unknown, it is forgotten.
    CHECK_FALSE(e.spot(eye, aim, 1, 0.5, kept, other));
    REQUIRE(e.spot(eye, aim, 100, 0.5, kept, 12345));
    CHECK(kept.instance == best.instance);
}

TEST_CASE("the night stalker hides by day, hunts after dark and flees a ship") {
    const Plain plain;
    Ecosystem e(plain, bare());
    e.addGroup("night_stalker", at(0), 1);
    run(e, 5, {at(50)}, kDay);
    REQUIRE(e.animals().size() == 1);
    CHECK(e.animals()[0].state == State::Hidden);
    (void)e.takeEvents();

    bool bitten = false;
    for (int i = 0; i < 600 && !bitten; ++i) {
        run(e, 0.1, {at(50)}, kNight);
        for (const Event& event : e.takeEvents()) bitten |= event.type == Event::Type::Attack;
    }
    CHECK(bitten);

    // A storm brings it out by day.
    run(e, 30, {at(200)}, {dvec3(0, 0, 1), true});
    CHECK(e.animals()[0].state != State::Hidden);

    const Observer ship{e.animals()[0].position + dvec3(3, 0, 3), 4.0, false};
    run(e, 3, ship, kNight);
    CHECK(e.animals()[0].state == State::Flee);
}

TEST_CASE("animals stay out of the water") {
    Plain plain;
    plain.waterEast = true;
    Ecosystem e(plain, bare());
    e.addGroup("grazer", at(-5), 8);
    // Frightened from the west, towards the sea.
    for (int i = 0; i < 600; ++i) {
        const f64 west = e.animals().empty() ? -30 : -30 + 25 * (i % 100) / 100.0;
        e.update(0.1, {at(west)}, kDay);
        for (const Animal& a : e.animals()) REQUIRE(glm::normalize(a.position).x * 1.5e6 <= 5.5);
    }
}

TEST_CASE("behaviour does not depend on the frame rate") {
    const Plain plain;
    Ecosystem slow(plain, bare()), fast(plain, bare());
    for (Ecosystem* e : {&slow, &fast}) e->addGroup("grazer", at(0), 6);
    for (int i = 0; i < 300; ++i) slow.update(Ecosystem::kStep * 3, {at(30)}, kDay);
    for (int i = 0; i < 900; ++i) fast.update(Ecosystem::kStep, {at(30)}, kDay);
    REQUIRE(slow.animals().size() == fast.animals().size());
    for (size_t i = 0; i < slow.animals().size(); ++i)
        CHECK(glm::distance(slow.animals()[i].position, fast.animals()[i].position) < 1e-6);
}

TEST_CASE("a herd's trail leads from the herd to the place it was drawn to") {
    const Plain plain;
    Ecosystem e(plain, bare());
    REQUIRE(e.addTrail("grazer", kSpot, glm::normalize(at(900))));
    CHECK_FALSE(e.addTrail("dragon", kSpot, kSpot));
    std::vector<Footprint> prints;
    for (const f64 east : {0.0, 450.0, 890.0}) {
        e.footprints(at(east), 40, prints);
        CHECK(prints.size() > 10);
        for (const Footprint& p : prints) CHECK(glm::distance(p.position, at(east)) <= 40);
    }
    e.footprints(at(2000), 40, prints);
    CHECK(prints.empty());
    e.update(0.1, {at(100)}, kDay);
    CHECK_FALSE(e.animals().empty());
}

TEST_CASE("the stalker's prints are there by day") {
    const Plain plain;
    Ecosystem e(plain, bare());
    e.addGroup("night_stalker", at(0), 1);
    e.update(0.1, {at(20)}, kDay);
    std::vector<Footprint> prints;
    e.footprints(at(0), 200, prints);
    CHECK(prints.size() > 10);
}

TEST_CASE("creature meshes are closed, face outwards and every part has a pose") {
    for (const BodyPlan plan : {BodyPlan::Grazer, BodyPlan::Burrower, BodyPlan::Stalker}) {
        const BodyModel body = makeBody(plan);
        for (const BodyPart& part : body.parts) {
            REQUIRE_FALSE(part.mesh.indices.empty());
            REQUIRE(part.mesh.normals.size() == part.mesh.positions.size());
            f64 volume = 0;
            for (size_t i = 0; i < part.mesh.indices.size(); i += 3)
                volume += glm::dot(part.mesh.positions[part.mesh.indices[i]],
                                   glm::cross(part.mesh.positions[part.mesh.indices[i + 1]],
                                              part.mesh.positions[part.mesh.indices[i + 2]]));
            CHECK(volume > 0);
        }
        Animal a;
        std::vector<PartPose> poses;
        for (const State state : {State::Graze, State::Sleep, State::Flee, State::Stalk}) {
            a.state = state;
            a.speed = state == State::Flee ? 5.0 : 0.0;
            pose(plan, a, 1.0, poses);
            CHECK(poses.size() == body.parts.size());
        }
    }
}
