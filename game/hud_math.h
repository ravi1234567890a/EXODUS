#pragma once
// Where a place in the world shows on the screen, for the in-game display's markers. No window or drawing code.
#include "core/types.h"

#include <algorithm>
#include <cmath>
#include <span>

namespace exo::game {

struct ScreenPoint {
    f64 x = 0, y = 0;    // pixels from the top left
    bool inView = false; // false: clamped to the edge, on the side to turn towards
};

// `orientation` takes camera space (looking down -Z) to the frame `point` and `camera` are in. A point outside the
// screen, or behind the camera, is put `margin` pixels inside the edge.
inline ScreenPoint placeMarker(const dvec3& point, const dvec3& camera, const dquat& orientation, f64 verticalFov,
                               f64 width, f64 height, f64 margin) {
    const dvec3 local = glm::inverse(orientation) * (point - camera);
    const f64 focal = 0.5 * height / std::tan(0.5 * verticalFov);
    const f64 cx = 0.5 * width, cy = 0.5 * height;
    const f64 halfX = std::max(1.0, cx - margin), halfY = std::max(1.0, cy - margin);
    if (local.z < -1e-6) {
        const f64 x = local.x / -local.z * focal, y = -local.y / -local.z * focal;
        if (std::abs(x) <= halfX && std::abs(y) <= halfY) return {cx + x, cy + y, true};
    }
    // Only the direction across the screen matters now. Straight behind points down, as "turn round".
    f64 x = local.x, y = -local.y;
    if (std::abs(x) < 1e-9 && std::abs(y) < 1e-9) y = 1.0;
    const f64 reach = std::min(halfX / std::max(std::abs(x), 1e-12), halfY / std::max(std::abs(y), 1e-12));
    return {cx + x * reach, cy + y * reach, false};
}

// A rectangle on the screen, in pixels.
struct Box {
    f64 x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    [[nodiscard]] bool overlaps(const Box& o) const { return x0 < o.x1 && o.x0 < x1 && y0 < o.y1 && o.y0 < y1; }
};

// Where a label `width` by `height`, wanted with its middle at `x` and its top at `y`, goes so that it stays on the
// screen and covers none of `taken`: the free place above or below them that is nearest the wanted one. If there is
// none it stays where it was wanted, on the screen.
inline Box placeBox(f64 x, f64 y, f64 width, f64 height, f64 screenW, f64 screenH, std::span<const Box> taken) {
    const f64 left = std::clamp(x - 0.5 * width, 0.0, std::max(0.0, screenW - width));
    const f64 lowest = std::max(0.0, screenH - height);
    const auto at = [&](f64 top) { return Box{left, top, left + width, top + height}; };
    Box best = at(std::clamp(y, 0.0, lowest));
    f64 nearest = -1.0;
    const auto consider = [&](f64 top) {
        if (top < 0.0 || top > lowest) return;
        const Box box = at(top);
        const f64 moved = std::abs(top - y);
        if (nearest >= 0.0 && moved >= nearest) return;
        if (std::any_of(taken.begin(), taken.end(), [&](const Box& t) { return box.overlaps(t); })) return;
        best = box, nearest = moved;
    };
    consider(std::clamp(y, 0.0, lowest));
    for (const Box& t : taken) {
        consider(t.y1);
        consider(t.y0 - height);
    }
    return best;
}

// The step between a scale's ticks: the display's speed and height scales are coarser the larger the value.
inline f64 tapeStep(f64 value) { return std::pow(10.0, std::floor(std::log10(std::max(std::abs(value), 100.0)))) / 10.0; }

// Which way `direction` points over the ground at `position` on a planet at the origin, in degrees east of north,
// 0 up to 360. The poles are on the y axis.
inline f64 bearingDegrees(const dvec3& position, const dvec3& direction) {
    const dvec3 up = glm::normalize(position);
    dvec3 east = glm::cross(dvec3(0.0, 1.0, 0.0), up);
    east = glm::length(east) > 1e-9 ? glm::normalize(east) : dvec3(1.0, 0.0, 0.0);
    const dvec3 north = glm::cross(up, east);
    const f64 degrees = glm::degrees(std::atan2(glm::dot(direction, east), glm::dot(direction, north)));
    return degrees < 0.0 ? degrees + 360.0 : degrees;
}

// How much the display, drawn for a screen 1920 by 1080, grows or shrinks. Narrow screens go by their width, and
// small ones stop shrinking where the smallest words would stop being readable.
inline f64 hudScale(f64 width, f64 height) { return std::max(0.75, std::min(height / 1080.0, width / 1600.0)); }

} // namespace exo::game
