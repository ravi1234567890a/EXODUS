#include "flight/ship_shape.h"

#include "flight/ship.h"

namespace exo::flight {

namespace {

void triangle(Shape& s, vec3 a, vec3 b, vec3 c) {
    const vec3 normal = glm::normalize(glm::cross(b - a, c - a));
    for (const vec3& p : {a, b, c}) {
        s.indices.push_back(static_cast<u32>(s.vertices.size()));
        s.vertices.push_back({p, normal});
    }
}

// A convex solid given by its faces' corners; each face is wound to point away from the middle.
void face(Shape& s, vec3 middle, vec3 a, vec3 b, vec3 c) {
    if (glm::dot(glm::cross(b - a, c - a), (a + b + c) / 3.0f - middle) < 0.0f) std::swap(b, c);
    triangle(s, a, b, c);
}

void box(Shape& s, vec3 centre, vec3 half) {
    for (int axis = 0; axis < 3; ++axis)
        for (const float side : {-1.0f, 1.0f}) {
            vec3 corners[4];
            for (int i = 0; i < 4; ++i) {
                vec3 p(0.0f);
                p[axis] = side;
                p[(axis + 1) % 3] = i == 1 || i == 2 ? 1.0f : -1.0f;
                p[(axis + 2) % 3] = i >= 2 ? 1.0f : -1.0f;
                corners[i] = centre + p * half;
            }
            face(s, centre, corners[0], corners[1], corners[2]);
            face(s, centre, corners[0], corners[2], corners[3]);
        }
}

} // namespace

Shape makeShipShape(bool gearDown) {
    Shape s;
    // Fuselage: a long wedge from the nose to a tail block.
    const vec3 nose(0, -0.3f, -7.0f), middle(0, 0, 1.0f);
    const vec3 top(0, 1.8f, -0.5f), left(-1.7f, -0.2f, 2.0f), right(1.7f, -0.2f, 2.0f), belly(0, -1.2f, 0.0f);
    const vec3 tail(0, 0.4f, 6.5f);
    for (const vec3& end : {nose, tail}) {
        face(s, middle, end, top, right);
        face(s, middle, end, right, belly);
        face(s, middle, end, belly, left);
        face(s, middle, end, left, top);
    }
    // Wings and fin.
    for (const float side : {-1.0f, 1.0f}) {
        const vec3 root0(side * 1.0f, -0.2f, -1.0f), root1(side * 1.0f, -0.2f, 4.5f);
        const vec3 tip(side * 5.5f, -0.4f, 3.5f), thick(side * 1.0f, 0.3f, 2.0f);
        const vec3 centre = (root0 + root1 + tip + thick) / 4.0f;
        face(s, centre, root0, tip, thick);
        face(s, centre, thick, tip, root1);
        face(s, centre, root0, root1, tip);
        face(s, centre, root0, thick, root1);
    }
    const vec3 f0(0, 0.6f, 3.5f), f1(0, 0.4f, 6.5f), f2(0, 2.4f, 6.2f), f3(0.25f, 0.6f, 5.0f);
    const vec3 finCentre = (f0 + f1 + f2 + f3) / 4.0f;
    face(s, finCentre, f0, f1, f2);
    face(s, finCentre, f0, f2, f3);
    face(s, finCentre, f1, f3, f2);
    face(s, finCentre, f0, f3, f1);

    if (gearDown) {
        const float foot = -static_cast<float>(Ship::kGearHeight);
        for (const vec3& at : {vec3(0, 0, -4.5f), vec3(-3.0f, 0, 2.25f), vec3(3.0f, 0, 2.25f)}) {
            box(s, {at.x, (foot - 0.5f) * 0.5f, at.z}, {0.12f, (-0.5f - foot) * 0.5f, 0.12f});
            box(s, {at.x, foot + 0.1f, at.z}, {0.4f, 0.1f, 0.5f});
        }
    }
    return s;
}

} // namespace exo::flight
