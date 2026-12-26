#include "hud_math.h"
#include "menu.h"

#include <doctest.h>
#include <vector>

using namespace exo;
using namespace exo::game;

TEST_CASE("a free label stays where it was wanted") {
    const Box b = placeBox(500, 300, 100, 40, 1920, 1080, {});
    CHECK(b.x0 == doctest::Approx(450));
    CHECK(b.y0 == doctest::Approx(300));
}

TEST_CASE("labels stay on the screen") {
    const Box low = placeBox(1915, 1075, 100, 40, 1920, 1080, {});
    CHECK(low.x1 <= 1920);
    CHECK(low.y1 <= 1080);
}

TEST_CASE("labels do not cover each other or the panels") {
    std::vector<Box> taken{{1600, 0, 1920, 400}};
    for (int i = 0; i < 4; ++i) {
        const Box b = placeBox(1850, 380, 120, 40, 1920, 1080, taken);
        for (const Box& t : taken) CHECK_FALSE(b.overlaps(t));
        taken.push_back(b);
    }
    // At the bottom edge the only free places are above.
    std::vector<Box> low;
    for (int i = 0; i < 3; ++i) {
        const Box b = placeBox(900, 1060, 120, 40, 1920, 1080, low);
        for (const Box& t : low) CHECK_FALSE(b.overlaps(t));
        CHECK(b.y1 <= 1080);
        low.push_back(b);
    }
}

TEST_CASE("the display grows with the screen and stays readable on small ones") {
    CHECK(hudScale(1920, 1080) == doctest::Approx(1.0));
    CHECK(hudScale(2560, 1600) == doctest::Approx(1600.0 / 1080.0));
    CHECK(hudScale(1280, 1024) == doctest::Approx(0.8)); // narrow: by its width
    CHECK(hudScale(640, 400) == doctest::Approx(0.75));
}

TEST_CASE("the scales and the heading") {
    CHECK(tapeStep(0.0) == doctest::Approx(10.0));
    CHECK(tapeStep(940.0) == doctest::Approx(10.0));
    CHECK(tapeStep(2500.0) == doctest::Approx(100.0));
    CHECK(tapeStep(220000.0) == doctest::Approx(10000.0));
    const dvec3 there(100.0, 0.0, 0.0); // on the equator: north is +y, east is -z
    CHECK(bearingDegrees(there, dvec3(0.0, 1.0, 0.0)) == doctest::Approx(0.0));
    CHECK(bearingDegrees(there, dvec3(0.0, 0.0, -1.0)) == doctest::Approx(90.0));
    CHECK(bearingDegrees(there, dvec3(0.0, 0.0, 1.0)) == doctest::Approx(270.0));
}

TEST_CASE("the pause menu") {
    PauseMenu menu;
    CHECK(menu.accept() == MenuAction::None);
    menu.back();
    REQUIRE(menu.open());
    menu.move(-1);
    CHECK(kMenuEntries[menu.selected()].action == MenuAction::Quit);
    menu.move(2);
    CHECK(kMenuEntries[menu.selected()].action == MenuAction::Controls);
    CHECK(menu.accept() == MenuAction::None);
    CHECK(menu.showingControls());
    menu.back(); // from the controls page to the menu, not out of it
    CHECK(menu.open());
    CHECK_FALSE(menu.showingControls());
    menu.select(2);
    CHECK(menu.accept() == MenuAction::Save);
    CHECK_FALSE(menu.open());
    menu.back();
    CHECK(menu.selected() == 0);
    menu.back();
    CHECK_FALSE(menu.open());
}
