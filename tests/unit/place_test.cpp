#include "place/place.h"

#include <doctest.h>

#include <cmath>

using namespace exo;

TEST_CASE("place: the game's places file reads, and names what it should") {
    auto places = place::loadPlaces(std::string(EXO_GAME_DATA_DIR) + "/../../assets/places/places.ini");
    REQUIRE(places);
    for (const char* world : {"home", "moon", "desert", "ice", "station"}) CHECK(places->contains(world));
    CHECK(places->at("moon").motes.count == 0); // no air, so nothing drifts
    CHECK(places->at("desert").outpost);
    CHECK(!places->at("home").outpost);
}

TEST_CASE("place: a line that does not parse is refused") {
    for (const char* text : {"[x]\nprop1 = 1 2 3", "[x]\nlight1 = 1 2", "[x]\npass1 = skiff 1 100 0 10", "[x]\nnoise = 1"}) {
        auto config = Config::parse(text);
        REQUIRE(config);
        CHECK(!place::parsePlaces(*config));
    }
}

TEST_CASE("place: every world has an outpost in the sun to arrive at") {
    for (const dvec3 sun : {dvec3(1, 0, 0), dvec3(-1, 0.3, 0), dvec3(0, -0.2, 1), dvec3(0.2, 0.9, -0.4)}) {
        const dvec3 site = place::arrivalSite(glm::normalize(sun));
        CHECK(std::abs(glm::length(site) - 1.0) < 1e-9);
        if (std::abs(glm::normalize(sun).y) < 0.5) CHECK(glm::dot(site, glm::normalize(sun)) > 0.3);
    }
}

TEST_CASE("place: craft stay within their reach and head where they go") {
    place::Traffic pass{"skiff", 3, 100.0, 2000.0, 50.0, 1.0, false};
    place::Traffic circle{"skiff", 3, 30.0, 150.0, 20.0, 1.0, true};
    for (u32 i = 0; i < 3; ++i)
        for (f64 t = 0.0; t < 400.0; t += 7.3) {
            const place::Flight a = place::flightAt(pass, i, t), b = place::flightAt(circle, i, t);
            CHECK(std::hypot(a.offset.x, a.offset.y) < 2200.0);
            CHECK(a.offset.z > 0.0);
            const f64 round = std::hypot(b.offset.x, b.offset.y);
            CHECK(round >= 150.0 - 1e-6);
            CHECK(round < 220.0);
            CHECK(std::abs(glm::length(a.heading) - 1.0) < 1e-9);
            const place::Flight next = place::flightAt(circle, i, t + 0.01);
            CHECK(glm::dot(glm::normalize(next.offset - b.offset), b.heading) > 0.99);
        }
}

TEST_CASE("place: motes stay in a box round the eye, wherever it goes") {
    place::Drift drift;
    drift.create(200, 3);
    drift.update({5.0, -1.0, 2.0}, 100.0);
    const dvec3 eye(1.5e6, -20.0, 3.0);
    for (u32 i = 0; i < drift.count(); ++i) {
        const dvec3 d = drift.position(i, eye) - eye;
        CHECK(std::abs(d.x) <= place::Drift::kHalf);
        CHECK(std::abs(d.y) <= place::Drift::kHalf);
        CHECK(std::abs(d.z) <= place::Drift::kHalf);
    }
}

TEST_CASE("place: a steady lamp stays lit and a beacon blinks") {
    place::Light steady;
    place::Light beacon;
    beacon.period = 2.0;
    beacon.share = 0.25;
    CHECK(place::lit(steady, 0, 12.3));
    CHECK(place::lit(beacon, 0, 0.1));
    CHECK(!place::lit(beacon, 0, 1.0));
}
