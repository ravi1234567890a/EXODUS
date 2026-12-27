#include "camera_feel.h"

#include <doctest.h>

using namespace exo;
using namespace exo::game;

namespace {

Heard flying() {
    Heard h;
    h.piloting = true;
    h.ship = dvec3(0.0, 1000.0, 0.0);
    return h;
}

// Flies for half a second, touches down, and reports the camera `seconds` later.
render::Camera afterLanding(f64 rate, f64 seconds, f64 strength) {
    CameraFeel feel;
    render::Camera camera;
    Heard h = flying();
    h.climb = -4.0;
    const f64 step = 1.0 / rate;
    for (int i = 0; i < static_cast<int>(rate / 2); ++i) {
        camera = {};
        feel.apply(camera, h, {0, 1, 0}, step, strength);
    }
    h.landed = true;
    for (int i = 0; i <= static_cast<int>(rate * seconds); ++i) {
        camera = {};
        feel.apply(camera, h, {0, 1, 0}, step, strength);
    }
    return camera;
}

} // namespace

TEST_CASE("a landing dips the view the same at any frame rate") {
    const render::Camera slow = afterLanding(30.0, 0.2, 1.0), fast = afterLanding(240.0, 0.2, 1.0);
    CHECK(slow.position.y < -0.05);
    CHECK(fast.position.y == doctest::Approx(slow.position.y).epsilon(0.2));
    CHECK(std::abs(afterLanding(60.0, 2.0, 1.0).position.y) < 0.001);
}

TEST_CASE("with camera motion off the view is left exactly where it was put") {
    const render::Camera camera = afterLanding(60.0, 0.1, 0.0);
    CHECK(camera.position == dvec3(0.0));
    CHECK(camera.orientation == dquat(1.0, 0.0, 0.0, 0.0));
    CHECK(camera.verticalFov == 1.0f);
}

TEST_CASE("boost widens the view") {
    CameraFeel feel;
    render::Camera camera;
    Heard h = flying();
    h.boost = true;
    for (int i = 0; i < 120; ++i) {
        camera = {};
        feel.apply(camera, h, {0, 1, 0}, 1.0 / 60.0, 1.0);
    }
    CHECK(camera.verticalFov == doctest::Approx(1.0 + glm::radians(CameraFeel::kBoostWiden)).epsilon(0.01));
}

TEST_CASE("getting out moves the view across rather than cutting to it") {
    CameraFeel feel;
    render::Camera camera;
    Heard h = flying();
    feel.apply(camera, h, {0, 1, 0}, 1.0 / 60.0, 1.0);

    Heard out;
    out.onFoot = true;
    camera = {};
    camera.position = dvec3(10.0, 0.0, 0.0);
    feel.apply(camera, out, {0, 1, 0}, 1.0 / 60.0, 1.0);
    CHECK(camera.position.x < 0.1);
    for (int i = 0; i < 60; ++i) {
        camera = {};
        camera.position = dvec3(10.0, 0.0, 0.0);
        feel.apply(camera, out, {0, 1, 0}, 1.0 / 60.0, 1.0);
    }
    CHECK(camera.position.x == doctest::Approx(10.0));
}
