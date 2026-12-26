#pragma once
// All static geometry lives in one vertex buffer and one index buffer, so that a whole scene is one indirect draw.
#include "gpu/device.h"
#include "shared/scene.h"

#include <span>
#include <vector>

namespace exo::render {

struct MeshTag;
using MeshHandle = Handle<MeshTag>;

struct MeshData {
    std::vector<shader::Vertex> vertices;
    std::vector<u32> indices;
};

[[nodiscard]] u32 packOctahedral(vec3 unit);
[[nodiscard]] vec3 unpackOctahedral(u32 packed);
[[nodiscard]] u32 packTangent(vec3 unit, bool negativeBitangent);

// Test and tool geometry.
[[nodiscard]] MeshData makeSphere(f32 radius, u32 rings, u32 segments);
[[nodiscard]] MeshData makeBox(vec3 halfExtents);

class MeshPool : NonCopyable {
public:
    MeshPool(gpu::Device& device, u32 maxVertices, u32 maxIndices, u32 maxMeshes);
    ~MeshPool();

    // Fails when the pool is full. Call between beginFrame and endFrame.
    Result<MeshHandle> add(const MeshData& data);
    void remove(MeshHandle h); // the space is reused once no frame in flight can read it
    void beginFrame();         // releases space retired long enough ago

    [[nodiscard]] size_t size() const { return m_meshes.size(); }
    [[nodiscard]] bool alive(MeshHandle h) const { return m_meshes.get(h) != nullptr; }
    [[nodiscard]] u32 triangles(MeshHandle h) const;
    [[nodiscard]] vec4 boundingSphere(MeshHandle h) const; // mesh space centre, radius; the mesh must be alive
    [[nodiscard]] gpu::BufferHandle vertexBuffer() const { return m_vertices; }
    [[nodiscard]] gpu::BufferHandle indexBuffer() const { return m_indices; }
    [[nodiscard]] gpu::BufferHandle meshBuffer() const { return m_table; }

private:
    struct Entry {
        shader::Mesh gpu{};
        VmaVirtualAllocation vertices = VK_NULL_HANDLE, indices = VK_NULL_HANDLE;
    };
    struct Retired {
        u64 frame;
        Entry entry;
    };
    gpu::Device& m_device;
    gpu::BufferHandle m_vertices, m_indices, m_table;
    VmaVirtualBlock m_vertexSpace = nullptr, m_indexSpace = nullptr; // sizes in elements
    u32 m_maxMeshes;
    HandlePool<Entry, MeshTag> m_meshes;
    std::vector<Retired> m_retired;
};

} // namespace exo::render
