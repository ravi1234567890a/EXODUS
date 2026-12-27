#include "ecosystem/body.h"

#include <algorithm>
#include <cmath>
#include <glm/gtc/constants.hpp>
#include <glm/gtc/quaternion.hpp>

namespace exo::ecosystem {
namespace {

struct Ring {
    vec3 centre;
    f32 rx, ry; // half width and half height
};

void addTriangle(Mesh& m, u32 a, u32 b, u32 c, const vec3& inside) {
    const vec3 p = m.positions[a], q = m.positions[b], r = m.positions[c];
    const vec3 n = glm::cross(q - p, r - p);
    if (glm::dot(n, n) < 1e-14f) return; // no area, at a pointed end
    if (glm::dot(n, (p + q + r) / 3.0f - inside) < 0) std::swap(b, c);
    m.indices.insert(m.indices.end(), {a, b, c});
}

// A closed tube through the rings, with rounded ends.
Mesh tube(const std::vector<Ring>& spine, u32 sides = 10) {
    std::vector<Ring> rings;
    const auto tip = [&](const Ring& end, const Ring& next) {
        const vec3 out = glm::normalize(end.centre - next.centre) * std::min(end.rx, end.ry) * 0.7f;
        return std::pair{Ring{end.centre + out * 0.7f, end.rx * 0.6f, end.ry * 0.6f},
                         Ring{end.centre + out, 0.0f, 0.0f}};
    };
    const auto front = tip(spine.front(), spine[1]);
    const auto back = tip(spine.back(), spine[spine.size() - 2]);
    rings.push_back(front.second);
    rings.push_back(front.first);
    rings.insert(rings.end(), spine.begin(), spine.end());
    rings.push_back(back.first);
    rings.push_back(back.second);

    Mesh m;
    for (size_t i = 0; i < rings.size(); ++i) {
        const vec3 along = glm::normalize(rings[std::min(i + 1, rings.size() - 1)].centre - rings[i ? i - 1 : 0].centre);
        vec3 side = glm::cross(along, vec3(0, 1, 0));
        side = glm::dot(side, side) > 1e-6f ? glm::normalize(side) : vec3(1, 0, 0);
        const vec3 up = glm::cross(side, along);
        for (u32 s = 0; s <= sides; ++s) {
            const f32 a = glm::two_pi<f32>() * static_cast<f32>(s % sides) / static_cast<f32>(sides);
            m.positions.push_back(rings[i].centre + side * (std::cos(a) * rings[i].rx) +
                                  up * (std::sin(a) * rings[i].ry));
            m.uvs.push_back({static_cast<f32>(s) / sides, static_cast<f32>(i) / (rings.size() - 1)});
        }
    }
    const u32 row = sides + 1;
    for (size_t i = 0; i + 1 < rings.size(); ++i) {
        const vec3 inside = (rings[i].centre + rings[i + 1].centre) * 0.5f;
        for (u32 s = 0; s < sides; ++s) {
            const u32 a = static_cast<u32>(i) * row + s, b = a + 1, c = a + row, d = c + 1;
            addTriangle(m, a, b, d, inside);
            addTriangle(m, a, d, c, inside);
        }
    }
    return m;
}

void append(Mesh& to, const Mesh& from) {
    const u32 base = static_cast<u32>(to.positions.size());
    to.positions.insert(to.positions.end(), from.positions.begin(), from.positions.end());
    to.uvs.insert(to.uvs.end(), from.uvs.begin(), from.uvs.end());
    for (const u32 i : from.indices) to.indices.push_back(base + i);
}

void smooth(Mesh& m) {
    m.normals.assign(m.positions.size(), vec3(0.0f));
    for (size_t i = 0; i < m.indices.size(); i += 3) {
        const u32 a = m.indices[i], b = m.indices[i + 1], c = m.indices[i + 2];
        const vec3 n = glm::cross(m.positions[b] - m.positions[a], m.positions[c] - m.positions[a]);
        m.normals[a] += n, m.normals[b] += n, m.normals[c] += n;
    }
    for (vec3& n : m.normals) n = glm::dot(n, n) > 1e-16f ? glm::normalize(n) : vec3(0, 1, 0);
}

BodyPart part(Mesh mesh, const vec3& color, const vec3& glow = vec3(0.0f)) {
    smooth(mesh);
    return {std::move(mesh), color, glow};
}

// The shape of a walker on four legs. Parts, in order: trunk, neck with head, eyes, tail, then for each leg
// (front left, front right, back left, back right) its upper and lower half.
struct Frame {
    f32 hipHeight;     // of the leg joints
    f32 halfWidth;     // between the legs
    f32 front, back;   // z of the leg pairs
    vec3 neck, tail;   // joints
    f32 upper, lower;  // leg lengths; together hipHeight
    f32 grazeDip;      // radians the neck drops to reach the ground
};

Frame frame(BodyPlan plan) {
    switch (plan) {
    case BodyPlan::Grazer: return {0.86f, 0.24f, -0.42f, 0.48f, {0, 1.08f, -0.58f}, {0, 1.12f, 0.72f}, 0.43f, 0.43f, 1.95f};
    case BodyPlan::Stalker: return {0.72f, 0.24f, -0.5f, 0.55f, {0, 0.9f, -0.72f}, {0, 0.82f, 0.82f}, 0.38f, 0.34f, 0.9f};
    case BodyPlan::Burrower: break;
    }
    return {0.34f, 0.24f, -0.3f, 0.38f, {0, 0.7f, -0.4f}, {0, 0.55f, 0.55f}, 0.18f, 0.16f, 0.8f};
}

Mesh pair(const Mesh& left) { // the mesh and its mirror image
    Mesh right = left;
    for (vec3& p : right.positions) p.x = -p.x;
    for (size_t i = 0; i < right.indices.size(); i += 3) std::swap(right.indices[i + 1], right.indices[i + 2]);
    Mesh out = left;
    append(out, right);
    return out;
}

} // namespace

BodyModel makeBody(BodyPlan plan) {
    const Frame f = frame(plan);
    BodyModel out;
    vec3 hide, dark, glow(0.0f), eye(0.01f);
    Mesh trunk, neck, eyes, tail;
    f32 thick = 1.0f;

    if (plan == BodyPlan::Grazer) {
        hide = {0.22f, 0.12f, 0.055f}, dark = {0.055f, 0.032f, 0.02f};
        trunk = tube({{{0, 1.06f, -0.66f}, 0.24f, 0.3f}, {{0, 1.08f, -0.36f}, 0.36f, 0.45f},
                      {{0, 1.02f, 0.14f}, 0.34f, 0.38f}, {{0, 1.08f, 0.5f}, 0.31f, 0.36f},
                      {{0, 1.08f, 0.72f}, 0.16f, 0.22f}});
        neck = tube({{{0, 0, 0}, 0.19f, 0.22f}, {{0, 0.34f, -0.24f}, 0.12f, 0.14f}, {{0, 0.6f, -0.42f}, 0.1f, 0.11f},
                     {{0, 0.66f, -0.58f}, 0.13f, 0.13f}, {{0, 0.55f, -0.86f}, 0.06f, 0.06f}});
        // Two curved horns and ears.
        append(neck, pair(tube({{{0.08f, 0.73f, -0.52f}, 0.045f, 0.045f}, {{0.22f, 0.98f, -0.38f}, 0.032f, 0.032f},
                                {{0.24f, 1.1f, -0.14f}, 0.012f, 0.012f}}, 6)));
        append(neck, pair(tube({{{0.11f, 0.68f, -0.5f}, 0.04f, 0.02f}, {{0.27f, 0.7f, -0.45f}, 0.015f, 0.008f}}, 6)));
        eyes = pair(tube({{{0.115f, 0.68f, -0.66f}, 0.028f, 0.028f}, {{0.125f, 0.68f, -0.68f}, 0.028f, 0.028f}}, 6));
        tail = tube({{{0, 0, 0}, 0.07f, 0.07f}, {{0, -0.14f, 0.16f}, 0.04f, 0.04f}, {{0, -0.42f, 0.22f}, 0.08f, 0.08f}},
                    7);
    } else if (plan == BodyPlan::Stalker) {
        hide = {0.028f, 0.026f, 0.035f}, dark = {0.008f, 0.008f, 0.012f};
        glow = {900.0f, 420.0f, 20.0f}, eye = {0.8f, 0.4f, 0.02f};
        thick = 1.15f;
        trunk = tube({{{0, 0.86f, -0.78f}, 0.22f, 0.25f}, {{0, 0.9f, -0.45f}, 0.36f, 0.42f},
                      {{0, 0.76f, 0.1f}, 0.24f, 0.25f}, {{0, 0.83f, 0.55f}, 0.28f, 0.3f},
                      {{0, 0.82f, 0.82f}, 0.12f, 0.14f}});
        // A ridge of spines along the shoulders.
        for (int i = 0; i < 6; ++i) {
            const f32 z = -0.66f + 0.2f * i, h = 0.34f - 0.03f * i;
            append(trunk, tube({{{0, 1.12f, z}, 0.035f, 0.05f}, {{0, 1.12f + h, z + 0.16f}, 0.004f, 0.004f}}, 5));
        }
        neck = tube({{{0, 0, 0}, 0.2f, 0.22f}, {{0, 0.12f, -0.32f}, 0.14f, 0.16f}, {{0, 0.16f, -0.52f}, 0.19f, 0.17f},
                     {{0, 0.08f, -0.74f}, 0.11f, 0.09f}, {{0, 0.02f, -0.94f}, 0.06f, 0.05f}});
        append(neck, pair(tube({{{0.12f, 0.27f, -0.48f}, 0.05f, 0.025f}, {{0.2f, 0.5f, -0.36f}, 0.006f, 0.006f}}, 5)));
        eyes = pair(tube({{{0.11f, 0.22f, -0.66f}, 0.032f, 0.022f}, {{0.12f, 0.215f, -0.69f}, 0.032f, 0.022f}}, 6));
        tail = tube({{{0, 0, 0}, 0.11f, 0.12f}, {{0, -0.08f, 0.45f}, 0.08f, 0.08f}, {{0, -0.24f, 0.86f}, 0.05f, 0.05f},
                     {{0, -0.18f, 1.25f}, 0.015f, 0.015f}}, 8);
    } else {
        hide = {0.3f, 0.19f, 0.09f}, dark = {0.09f, 0.055f, 0.03f};
        thick = 1.0f;
        trunk = tube({{{0, 0.56f, -0.34f}, 0.26f, 0.27f}, {{0, 0.6f, 0.02f}, 0.36f, 0.37f},
                      {{0, 0.55f, 0.36f}, 0.34f, 0.34f}, {{0, 0.5f, 0.56f}, 0.14f, 0.16f}});
        neck = tube({{{0, 0, 0}, 0.2f, 0.2f}, {{0, 0.12f, -0.2f}, 0.24f, 0.22f}, {{0, 0.06f, -0.42f}, 0.12f, 0.1f},
                     {{0, 0.02f, -0.54f}, 0.05f, 0.045f}});
        append(neck, pair(tube({{{0.11f, 0.28f, -0.16f}, 0.07f, 0.035f}, {{0.19f, 0.6f, -0.04f}, 0.05f, 0.02f}}, 6)));
        eyes = pair(tube({{{0.19f, 0.17f, -0.32f}, 0.05f, 0.05f}, {{0.21f, 0.17f, -0.34f}, 0.05f, 0.05f}}, 6));
        tail = tube({{{0, 0, 0}, 0.12f, 0.12f}, {{0, 0.22f, 0.2f}, 0.08f, 0.08f}, {{0, 0.5f, 0.24f}, 0.04f, 0.04f}}, 7);
    }

    out.parts.push_back(part(std::move(trunk), hide));
    out.parts.push_back(part(std::move(neck), hide));
    out.parts.push_back(part(std::move(eyes), eye, glow));
    out.parts.push_back(part(std::move(tail), plan == BodyPlan::Burrower ? hide : dark));
    const f32 r = plan == BodyPlan::Burrower ? 0.1f : 0.1f * thick;
    for (int leg = 0; leg < 4; ++leg) {
        out.parts.push_back(part(
            tube({{{0, 0.04f, 0}, r * 1.25f, r * 1.5f}, {{0, -f.upper, 0}, r * 0.65f, r * 0.65f}}, 8), hide));
        out.parts.push_back(part(tube({{{0, 0, 0}, r * 0.62f, r * 0.62f},
                                       {{0, -f.lower + r * 0.6f, 0}, r * 0.45f, r * 0.45f},
                                       {{0, -f.lower + r * 0.4f, -r * 0.5f}, r * 0.6f, r * 0.4f}},
                                      8),
                                 dark));
    }
    return out;
}

Mesh makeFootprint() {
    Mesh m;
    append(m, tube({{{0, 0, -0.05f}, 0.26f, 0.015f}, {{0, 0, 0.2f}, 0.2f, 0.015f}}, 8));
    for (int toe = -1; toe <= 1; ++toe) {
        const f32 x = 0.24f * toe, z = toe ? -0.28f : -0.37f;
        append(m, tube({{{x, 0, z}, 0.085f, 0.012f}, {{x * 1.1f, 0, z - 0.09f}, 0.05f, 0.012f}}, 6));
    }
    smooth(m);
    return m;
}

void pose(BodyPlan plan, const Animal& a, f64 time, std::vector<PartPose>& out) {
    const Frame f = frame(plan);
    const f32 t = static_cast<f32>(time) + static_cast<f32>(a.id % 997) * 0.37f;
    const f32 phase = static_cast<f32>(a.stride);
    const bool moving = a.speed > 0.01;
    const bool running = a.state == State::Flee || a.state == State::Charge;
    const bool asleep = a.state == State::Sleep;
    const bool crouched = a.state == State::Stalk;
    const vec3 x(1, 0, 0), y(0, 1, 0);

    // How far the trunk has sunk towards the ground.
    f32 drop = asleep ? f.hipHeight * 0.72f : crouched ? f.hipHeight * 0.18f : 0.0f;
    if (moving) drop += std::abs(std::sin(phase * (running ? 1.0f : 2.0f))) * (running ? 0.07f : 0.015f);
    drop += static_cast<f32>(a.dug) * 1.6f; // underground
    const vec3 down(0, -drop, 0);

    f32 head = 0.0f; // positive raises it
    if (a.state == State::Graze) head = -f.grazeDip + 0.05f * std::sin(t * 2.3f);
    else if (a.state == State::Alert) head = 0.18f;
    else if (a.state == State::Charge) head = -0.35f;
    else if (asleep) head = -f.grazeDip * 0.7f;
    else if (crouched) head = -0.3f;
    else head = 0.04f * std::sin(t * 0.9f);
    const quat neck = glm::angleAxis(head, x);
    const f32 wag = (moving ? 0.25f : 0.15f) * std::sin(t * (running ? 5.0f : 1.4f));

    out.clear();
    out.push_back({down, quat(1, 0, 0, 0)});
    out.push_back({f.neck + down, neck});
    out.push_back({f.neck + down, neck});
    out.push_back({f.tail + down, glm::angleAxis(wag, y) * glm::angleAxis(running ? 0.5f : 0.0f, x)});

    for (int leg = 0; leg < 4; ++leg) {
        const bool hind = leg >= 2;
        const vec3 hip((leg % 2 ? 1.0f : -1.0f) * f.halfWidth, f.hipHeight - drop, hind ? f.back : f.front);
        // Walking moves diagonal pairs together; running moves the front pair against the hind pair.
        const f32 offset = running ? (hind ? glm::pi<f32>() : 0.0f) + 0.3f * (leg % 2)
                                   : ((leg == 0 || leg == 3) ? 0.0f : glm::pi<f32>());
        const f32 cycle = phase + offset;
        f32 swing = moving ? (running ? 0.75f : 0.4f) * std::sin(cycle) : 0.0f;
        f32 bend = moving ? (running ? 1.1f : 0.6f) * std::max(0.0f, std::cos(cycle)) : 0.0f;
        // Knees forward at the front, hocks back behind.
        f32 knee = hind ? bend : -bend;
        const f32 fold = std::clamp(drop / f.hipHeight, 0.0f, 0.85f);
        if (fold > 0.0f) {
            // Fold so that the feet stay on the ground: both halves lean by the same angle.
            const f32 lean = std::acos(std::clamp(1.0f - fold, -1.0f, 1.0f));
            swing += hind ? lean : -lean;
            knee += hind ? -2.0f * lean : 2.0f * lean;
        }
        const quat upper = glm::angleAxis(swing, x);
        out.push_back({hip, upper});
        out.push_back({hip + upper * vec3(0, -f.upper, 0), upper * glm::angleAxis(knee, x)});
    }
}

dquat stance(const dvec3& position, const dvec3& heading) {
    const dvec3 up = glm::normalize(position);
    const dvec3 forward = glm::normalize(heading - up * glm::dot(heading, up));
    const dvec3 right = glm::cross(forward, up);
    return glm::quat_cast(glm::dmat3(right, up, -forward));
}

} // namespace exo::ecosystem
