#include "hud_math.h"

#include <doctest.h>

using namespace exo;
using game::placeMarker;

TEST_CASE("markers sit where the camera sees the place, and at the edge on its side otherwise") {
    const dquat level(1.0, 0.0, 0.0, 0.0); // looking down -Z, +X right, +Y up
    const dvec3 eye(100.0, 2.0, 5.0);
    const f64 fov = glm::radians(90.0);
    const auto at = [&](const dvec3& offset) { return placeMarker(eye + offset, eye, level, fov, 1600, 900, 50); };

    const auto ahead = at({0, 0, -20});
    CHECK(ahead.inView);
    CHECK(ahead.x == doctest::Approx(800));
    CHECK(ahead.y == doctest::Approx(450));

    const auto upRight = at({5, 5, -20});
    CHECK(upRight.inView);
    CHECK(upRight.x > 800);
    CHECK(upRight.y < 450);

    const auto farLeft = at({-100, 0, -10});
    CHECK_FALSE(farLeft.inView);
    CHECK(farLeft.x == doctest::Approx(50));
    CHECK(farLeft.y == doctest::Approx(450));

    const auto behindRight = at({5, 0, 20});
    CHECK_FALSE(behindRight.inView);
    CHECK(behindRight.x == doctest::Approx(1550));

    const auto behind = at({0, 0, 20});
    CHECK_FALSE(behind.inView);
    CHECK(behind.y == doctest::Approx(850));
}
