#include "physics/collider.h"

#include <doctest.h>

#include <cmath>

using namespace exo;
using namespace exo::physics;

namespace {
// A 2 x 4 x 6 box at (10, 0, 0), and the same turned a quarter turn about +Y.
const char* kFile = "[still]\nbox0 = 10 0 0  1 2 3  0 0 0 1\n"
                    "[turned]\nbox0 = 10 0 0  1 2 3  0 0.70710678 0 0.70710678\n";
} // namespace

TEST_CASE("collider: a sphere is pushed out of the nearest face") {
    auto set = parseColliders(kFile);
    REQUIRE(set.ok());
    const Collider& box = set->at("still");
    CHECK_FALSE(pushSphere(box, {12.0, 0, 0}, 0.5).has_value());
    auto touching = pushSphere(box, {11.2, 0, 0}, 0.5);
    REQUIRE(touching);
    CHECK(touching->normal.x == doctest::Approx(1.0));
    CHECK(touching->depth == doctest::Approx(0.3));
    auto inside = pushSphere(box, {10.0, 1.9, 0}, 0.0);
    REQUIRE(inside);
    CHECK(inside->normal.y == doctest::Approx(1.0));
    CHECK(inside->depth == doctest::Approx(0.1));
}

TEST_CASE("collider: rotation turns the box with it") {
    auto set = parseColliders(kFile);
    REQUIRE(set.ok());
    const Collider& turned = set->at("turned"); // now 6 wide in X and 2 deep in Z
    CHECK(pushSphere(turned, {12.5, 0, 0}, 0.0).has_value());
    CHECK_FALSE(pushSphere(turned, {10.0, 0, 1.5}, 0.0).has_value());
    CHECK(turned.boundsMax.x == doctest::Approx(13.0));
    CHECK(turned.boundsMax.z == doctest::Approx(1.0));
}

TEST_CASE("collider: a ray finds the top of a box") {
    auto set = parseColliders(kFile);
    REQUIRE(set.ok());
    const Collider& box = set->at("still");
    auto hit = raycast(box, {10, 10, 0}, {0, -1, 0}, 20.0);
    REQUIRE(hit);
    CHECK(hit->distance == doctest::Approx(8.0));
    CHECK(hit->normal.y == doctest::Approx(1.0));
    CHECK_FALSE(raycast(box, {10, 10, 0}, {0, -1, 0}, 5.0).has_value());
    CHECK_FALSE(raycast(box, {20, 10, 0}, {0, -1, 0}, 20.0).has_value());
    CHECK_FALSE(raycast(box, {10, 0, 0}, {0, -1, 0}, 20.0).has_value()); // starts inside
}

TEST_CASE("collider: damaged files are refused") {
    CHECK_FALSE(parseColliders("[a]\nbox0 = 1 2 3\n").ok());
    CHECK_FALSE(parseColliders("[a]\nbox0 = 0 0 0 -1 1 1 0 0 0 1\n").ok());
    CHECK_FALSE(parseColliders("[a]\nbox0 = 0 0 0 1 1 1 0 0 0 0\n").ok());
    CHECK_FALSE(parseColliders("box0 = 0 0 0 1 1 1 0 0 0 1\n").ok());
}
