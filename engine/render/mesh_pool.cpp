#include "render/mesh_pool.h"

#include <algorithm>
#include <cmath>
#include <glm/gtc/constants.hpp>
#include <glm/gtc/packing.hpp>

namespace exo::render {

u32 packOctahedral(vec3 n) {
    n /= std::abs(n.x) + std::abs(n.y) + std::abs(n.z);
    vec2 e(n.x, n.y);
    if (n.z < 0.0f)
        e = vec2((1.0f - std::abs(n.y)) * (n.x >= 0 ? 1.0f : -1.0f), (1.0f - std::abs(n.x)) * (n.y >= 0 ? 1.0f : -1.0f));
    return glm::packSnorm2x16(e);
}

vec3 unpackOctahedral(u32 packed) {
    const vec2 e = glm::unpackSnorm2x16(packed);
    vec3 n(e.x, e.y, 1.0f - std::abs(e.x) - std::abs(e.y));
    const f32 t = std::max(-n.z, 0.0f);
    n.x += n.x >= 0 ? -t : t;
    n.y += n.y >= 0 ? -t : t;
    return glm::normalize(n);
}

u32 packTangent(vec3 unit, bool negativeBitangent) {
    return (packOctahedral(unit) & ~1u) | (negativeBitangent ? 1u : 0u);
}

MeshData makeSphere(f32 radius, u32 rings, u32 segments) {
    MeshData m;
    for (u32 r = 0; r <= rings; ++r)
        for (u32 s = 0; s <= segments; ++s) {
            const f32 u = static_cast<f32>(s) / static_cast<f32>(segments);
            const f32 v = static_cast<f32>(r) / static_cast<f32>(rings); // 0 at the south pole
            const f32 phi = u * glm::two_pi<f32>(), theta = (v - 0.5f) * glm::pi<f32>();
            const vec3 n(std::cos(theta) * std::sin(phi), std::sin(theta), std::cos(theta) * std::cos(phi));
            const vec3 t(std::cos(phi), 0.0f, -std::sin(phi));
            m.vertices.push_back({n * radius, packOctahedral(n), {u, v}, packTangent(t, false), ~0u});
        }
    for (u32 r = 0; r < rings; ++r)
        for (u32 s = 0; s < segments; ++s) {
            const u32 a = r * (segments + 1) + s, b = a + 1, c = a + segments + 1, d = c + 1;
            if (r > 0) m.indices.insert(m.indices.end(), {a, b, d});         // no area at the south pole
            if (r + 1 < rings) m.indices.insert(m.indices.end(), {a, d, c}); // nor at the north pole
        }
    return m;
}

MeshData makeBox(vec3 h) {
    MeshData m;
    for (int axis = 0; axis < 3; ++axis)
        for (int side = 0; side < 2; ++side) {
            vec3 n(0.0f), t(0.0f);
            n[axis] = side ? 1.0f : -1.0f;
            t[(axis + 1) % 3] = 1.0f;
            const vec3 b = glm::cross(n, t);
            const u32 base = static_cast<u32>(m.vertices.size());
            for (int c = 0; c < 4; ++c) {
                const f32 u = static_cast<f32>(c & 1), v = static_cast<f32>(c >> 1);
                const vec3 p = (n + t * (u * 2 - 1) + b * (v * 2 - 1)) * h;
                m.vertices.push_back({p, packOctahedral(n), {u, v}, packTangent(t, false), ~0u});
            }
            m.indices.insert(m.indices.end(), {base, base + 1, base + 3, base, base + 3, base + 2});
        }
    return m;
}

MeshPool::MeshPool(gpu::Device& device, u32 maxVertices, u32 maxIndices, u32 maxMeshes)
    : m_device(device), m_maxMeshes(maxMeshes) {
    using gpu::MemoryKind;
    m_vertices = device.createBuffer({u64{maxVertices} * sizeof(shader::Vertex), MemoryKind::Gpu, "vertices"});
    m_indices = device.createBuffer({u64{maxIndices} * sizeof(u32), MemoryKind::Gpu, "indices"});
    m_table = device.createBuffer({u64{maxMeshes} * sizeof(shader::Mesh), MemoryKind::Gpu, "meshes"});
    VmaVirtualBlockCreateInfo info{};
    info.size = maxVertices;
    VK_CHECK(vmaCreateVirtualBlock(&info, &m_vertexSpace));
    info.size = maxIndices;
    VK_CHECK(vmaCreateVirtualBlock(&info, &m_indexSpace));
}

MeshPool::~MeshPool() {
    vmaClearVirtualBlock(m_vertexSpace);
    vmaClearVirtualBlock(m_indexSpace);
    vmaDestroyVirtualBlock(m_vertexSpace);
    vmaDestroyVirtualBlock(m_indexSpace);
    m_device.destroy(m_vertices);
    m_device.destroy(m_indices);
    m_device.destroy(m_table);
}

Result<MeshHandle> MeshPool::add(const MeshData& data) {
    if (data.vertices.empty() || data.indices.empty()) return Error{"empty mesh"};
    if (m_meshes.size() + m_retired.size() >= m_maxMeshes) return Error{"mesh table full"};
    Entry e;
    VmaVirtualAllocationCreateInfo want{};
    VkDeviceSize firstVertex = 0, firstIndex = 0;
    want.size = data.vertices.size();
    if (vmaVirtualAllocate(m_vertexSpace, &want, &e.vertices, &firstVertex) != VK_SUCCESS)
        return Error{"vertex pool full"};
    want.size = data.indices.size();
    if (vmaVirtualAllocate(m_indexSpace, &want, &e.indices, &firstIndex) != VK_SUCCESS) {
        vmaVirtualFree(m_vertexSpace, e.vertices);
        return Error{"index pool full"};
    }
    vec3 lo = data.vertices[0].position, hi = lo;
    for (const auto& v : data.vertices) lo = glm::min(lo, v.position), hi = glm::max(hi, v.position);
    const vec3 center = (lo + hi) * 0.5f;
    f32 radius = 0.0f;
    for (const auto& v : data.vertices) radius = std::max(radius, glm::distance(center, v.position));
    e.gpu = {vec4(center, radius), static_cast<u32>(firstIndex), static_cast<u32>(data.indices.size()),
             static_cast<u32>(firstVertex), 0};

    m_device.upload<shader::Vertex>(m_vertices, firstVertex * sizeof(shader::Vertex), data.vertices);
    m_device.upload<u32>(m_indices, firstIndex * sizeof(u32), data.indices);
    const shader::Mesh record = e.gpu;
    const MeshHandle h = m_meshes.insert(e);
    m_device.upload<shader::Mesh>(m_table, u64{h.index} * sizeof(shader::Mesh), std::span(&record, 1));
    return h;
}

void MeshPool::remove(MeshHandle h) {
    bool found = false;
    const Entry e = m_meshes.remove(h, &found);
    // The table slot can be reused at once: its upload runs before the next frame's draws, and earlier frames have
    // finished reading by then (the upload waits for them).
    if (found) m_retired.push_back({m_device.frameNumber(), e});
}

void MeshPool::beginFrame() {
    std::erase_if(m_retired, [&](const Retired& r) {
        if (m_device.frameNumber() < r.frame + gpu::kFramesInFlight) return false;
        vmaVirtualFree(m_vertexSpace, r.entry.vertices);
        vmaVirtualFree(m_indexSpace, r.entry.indices);
        return true;
    });
}

u32 MeshPool::triangles(MeshHandle h) const {
    const Entry* e = m_meshes.get(h);
    return e ? e->gpu.indexCount / 3 : 0;
}
vec4 MeshPool::boundingSphere(MeshHandle h) const {
    const Entry* e = m_meshes.get(h);
    EXO_ASSERT(e, "stale mesh handle");
    return e->gpu.boundingSphere;
}

} // namespace exo::render
