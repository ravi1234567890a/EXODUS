#include "world/frames.h"

#include "core/assert.h"

namespace exo {

const FrameTree::Node& FrameTree::node(FrameId id) const {
    const Node* n = m_frames.get(id);
    EXO_ASSERT(n, "dead reference frame {}", id.index);
    return *n;
}

FrameId FrameTree::create(FrameId parentId, const FrameMotion& motion) {
    if (parentId.valid()) {
        Node* p = m_frames.get(parentId);
        EXO_ASSERT(p, "dead parent frame");
        ++p->children;
    }
    return m_frames.insert({parentId, motion, 0});
}

void FrameTree::destroy(FrameId id) {
    const Node& n = node(id);
    EXO_ASSERT(n.children == 0, "frame still has {} children", n.children);
    if (Node* p = m_frames.get(n.parent)) --p->children;
    m_frames.remove(id);
}

void FrameTree::setMotion(FrameId id, const FrameMotion& motion) {
    EXO_ASSERT(alive(id), "dead reference frame");
    m_frames.get(id)->motion = motion;
}

const FrameMotion& FrameTree::motion(FrameId id) const { return node(id).motion; }
FrameId FrameTree::parent(FrameId id) const { return node(id).parent; }

FrameId FrameTree::commonAncestor(FrameId a, FrameId b) const {
    // Trees are a handful of levels deep, so the quadratic walk is the fastest option.
    for (FrameId x = a; x.valid(); x = node(x).parent)
        for (FrameId y = b; y.valid(); y = node(y).parent)
            if (x == y) return x;
    EXO_ASSERT(false, "frames {} and {} are in different trees", a.index, b.index);
    return {};
}

KinematicState FrameTree::toParent(const KinematicState& s) const {
    const Node& n = node(s.frame);
    const FrameMotion& m = n.motion;
    const dvec3 r = m.orientation * s.position;
    KinematicState out;
    out.frame = n.parent;
    out.position = m.position + r;
    out.velocity = m.velocity + m.orientation * s.velocity + glm::cross(m.angularVelocity, r);
    out.orientation = glm::normalize(m.orientation * s.orientation);
    out.angularVelocity = m.angularVelocity + m.orientation * s.angularVelocity;
    return out;
}

KinematicState FrameTree::toChild(const KinematicState& s, FrameId child) const {
    const FrameMotion& m = node(child).motion;
    const dquat inverse = glm::conjugate(m.orientation);
    const dvec3 r = s.position - m.position;
    KinematicState out;
    out.frame = child;
    out.position = inverse * r;
    out.velocity = inverse * (s.velocity - m.velocity - glm::cross(m.angularVelocity, r));
    out.orientation = glm::normalize(inverse * s.orientation);
    out.angularVelocity = inverse * (s.angularVelocity - m.angularVelocity);
    return out;
}

KinematicState FrameTree::convert(const KinematicState& s, FrameId to) const {
    const FrameId ancestor = commonAncestor(s.frame, to);
    KinematicState out = s;
    while (out.frame != ancestor) out = toParent(out);
    std::vector<FrameId> down;
    for (FrameId f = to; f != ancestor; f = node(f).parent) down.push_back(f);
    for (auto it = down.rbegin(); it != down.rend(); ++it) out = toChild(out, *it);
    return out;
}

dvec3 FrameTree::convertPosition(const WorldPosition& p, FrameId to) const {
    KinematicState s;
    s.frame = p.frame;
    s.position = p.local;
    return convert(s, to).position;
}

dvec3 FrameTree::convertDirection(FrameId from, const dvec3& direction, FrameId to) const {
    const FrameId ancestor = commonAncestor(from, to);
    dvec3 d = direction;
    for (FrameId f = from; f != ancestor; f = node(f).parent) d = node(f).motion.orientation * d;
    dquat down{1.0, 0.0, 0.0, 0.0};
    for (FrameId f = to; f != ancestor; f = node(f).parent) down = node(f).motion.orientation * down;
    return glm::conjugate(down) * d;
}

} // namespace exo
