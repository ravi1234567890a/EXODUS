// The mission files' sites must fit on the planets the game makes.
#include "gameplay/content.h"
#include "planet/earthlike.h"
#include "story_sites.h"

#include <doctest.h>

using namespace exo;

TEST_CASE("story sites: every wreck finds ground, for a range of seeds") {
    auto content = gameplay::Content::load(EXO_GAME_DATA_DIR);
    REQUIRE(content.ok());
    const auto requests = game::siteRequests(*content);
    REQUIRE(requests.size() == 4);
    CHECK(requests.front().id == "landing");
    for (const u64 seed : {u64{7}, u64{1}, u64{2}, u64{3}, u64{1234}}) {
        CAPTURE(seed);
        const planet::EarthlikeSurface surface(planet::EarthlikeRecipe{.seed = Seed{seed}});
        const auto placed = planet::placeSites(surface, requests);
        INFO((placed ? std::string() : placed.error()));
        CHECK(placed.ok());
    }
}
