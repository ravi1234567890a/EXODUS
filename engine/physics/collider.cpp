#include "physics/collider.h"

#include "core/config.h"
#include "core/file.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <limits>
#include <locale>
#include <sstream>

namespace exo::physics {
namespace {

// Ten numbers: centre, half extents, rotation (x y z w).
bool parseBox(const std::string& text, Box& box) {
    std::istringstream in(text);
    in.imbue(std::locale::classic()); // "0.5" on every machine
    f64 v[10];
    for (f64& x : v)
        if (!(in >> x) || !std::isfinite(x)) return false;
    in >> std::ws;
    if (!in.eof()) return false;
    box.centre = {v[0], v[1], v[2]};
    box.half = {v[3], v[4], v[5]};
    const dquat q(v[9], v[6], v[7], v[8]);
    if (box.half.x < 0 || box.half.y < 0 || box.half.z < 0 || std::abs(glm::length(q) - 1.0) > 0.01) return false;
    box.rotation = glm::normalize(q);
    return true;
}

bool outsideBounds(const Collider& c, const dvec3& centre, f64 radius) {
    for (int a = 0; a < 3; ++a)
        if (centre[a] + radius < c.boundsMin[a] || centre[a] - radius > c.boundsMax[a]) return true;
    return false;
}

std::optional<Push> pushBox(const Box& box, const dvec3& centre, f64 radius) {
    const dvec3 local = glm::conjugate(box.rotation) * (centre - box.centre);
    const dvec3 nearest = glm::clamp(local, -box.half, box.half);
    const dvec3 away = local - nearest;
    const f64 distance = glm::length(away);
    if (distance > 1e-9) { // centre outside the box
        if (distance >= radius) return std::nullopt;
        return Push{box.rotation * (away / distance), radius - distance};
    }
    // Centre inside: leave through the nearest face.
    int axis = 0;
    for (int a = 1; a < 3; ++a)
        if (box.half[a] - std::abs(local[a]) < box.half[axis] - std::abs(local[axis])) axis = a;
    dvec3 normal(0.0);
    normal[axis] = local[axis] < 0 ? -1.0 : 1.0;
    return Push{box.rotation * normal, box.half[axis] - std::abs(local[axis]) + radius};
}

std::optional<RayHit> rayBox(const Box& box, const dvec3& origin, const dvec3& direction) {
    const dquat toBox = glm::conjugate(box.rotation);
    const dvec3 o = toBox * (origin - box.centre), d = toBox * direction;
    f64 enter = -std::numeric_limits<f64>::infinity(), leave = std::numeric_limits<f64>::infinity();
    dvec3 normal(0.0);
    for (int a = 0; a < 3; ++a) {
        if (std::abs(d[a]) < 1e-12) {
            if (std::abs(o[a]) > box.half[a]) return std::nullopt;
            continue;
        }
        const f64 side = d[a] > 0 ? -1.0 : 1.0; // the face the ray meets first on this axis
        const f64 t0 = (side * box.half[a] - o[a]) / d[a], t1 = (-side * box.half[a] - o[a]) / d[a];
        if (t0 > enter) {
            enter = t0;
            normal = dvec3(0.0);
            normal[a] = side;
        }
        leave = std::min(leave, t1);
    }
    if (enter > leave || enter < 0) return std::nullopt;
    return RayHit{enter, box.rotation * normal};
}

} // namespace

Collider Collider::fromBoxes(std::vector<Box> boxes) {
    Collider c;
    c.boundsMin = dvec3(std::numeric_limits<f64>::max());
    c.boundsMax = -c.boundsMin;
    for (const Box& b : boxes) {
        const dmat3 axes = glm::mat3_cast(b.rotation);
        const dvec3 reach = glm::abs(axes[0]) * b.half.x + glm::abs(axes[1]) * b.half.y + glm::abs(axes[2]) * b.half.z;
        c.boundsMin = glm::min(c.boundsMin, b.centre - reach);
        c.boundsMax = glm::max(c.boundsMax, b.centre + reach);
    }
    c.boxes = std::move(boxes);
    return c;
}

Result<ColliderSet> parseColliders(std::string_view text) {
    auto config = Config::parse(text);
    if (!config) return Error{config.error()};
    std::map<std::string, std::vector<Box>> boxes;
    for (const auto& [key, value] : config->values()) {
        const auto dot = key.rfind('.');
        if (dot == std::string::npos) return Error{std::format("'{}' is outside a [variant] section", key)};
        Box box;
        if (!parseBox(value, box)) return Error{std::format("'{}' is not a box: '{}'", key, value)};
        boxes[key.substr(0, dot)].push_back(box);
    }
    ColliderSet set;
    for (auto& [name, list] : boxes) set.emplace(name, Collider::fromBoxes(std::move(list)));
    return set;
}

Result<ColliderSet> loadColliders(const std::string& path) {
    auto text = readTextFile(path);
    if (!text) return Error{text.error()};
    auto set = parseColliders(*text);
    if (!set) return Error{path + ": " + set.error()};
    return set;
}

std::optional<Push> pushSphere(const Collider& collider, const dvec3& centre, f64 radius) {
    std::optional<Push> deepest;
    if (outsideBounds(collider, centre, radius)) return deepest;
    for (const Box& box : collider.boxes)
        if (const auto push = pushBox(box, centre, radius); push && (!deepest || push->depth > deepest->depth))
            deepest = push;
    return deepest;
}

std::optional<RayHit> raycast(const Collider& collider, const dvec3& origin, const dvec3& direction, f64 maxDistance) {
    std::optional<RayHit> first;
    for (const Box& box : collider.boxes)
        if (const auto hit = rayBox(box, origin, direction);
            hit && hit->distance <= maxDistance && (!first || hit->distance < first->distance))
            first = hit;
    return first;
}

} // namespace exo::physics
