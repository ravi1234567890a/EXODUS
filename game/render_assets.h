#pragma once
// The meshes and materials one part of the game has added to the renderer, given back when it is destroyed. The world
// around the ship is destroyed and rebuilt on the way to another body, so nothing it adds may be left behind.
#include "model_mesh.h"
#include "render/renderer.h"

#include <string>
#include <vector>

namespace exo::game {

class RenderAssets : NonCopyable {
public:
    explicit RenderAssets(render::Renderer& renderer) : m_renderer(renderer) {}
    ~RenderAssets() { // the renderer must still exist
        for (const render::MeshHandle h : m_meshes) m_renderer.meshes().remove(h);
        for (const render::MaterialHandle h : m_materials) m_renderer.removeMaterial(h);
    }

    // As MeshPool::add: between Device::beginFrame and endFrame.
    [[nodiscard]] Result<render::MeshHandle> mesh(const render::MeshData& data) {
        auto handle = m_renderer.meshes().add(data);
        if (handle) m_meshes.push_back(*handle);
        return handle;
    }
    [[nodiscard]] render::MaterialHandle material(const MaterialDef& def) { return adopt(m_renderer.addMaterial(def)); }
    // assets/materials/<name>.material, with its textures streamed in.
    [[nodiscard]] Result<render::MaterialHandle> modelMaterial(const std::string& assetDirectory,
                                                               const std::string& name) {
        auto handle = loadModelMaterial(m_renderer, assetDirectory, name);
        if (handle) adopt(*handle);
        return handle;
    }
    // For a material something else added on this owner's behalf.
    render::MaterialHandle adopt(render::MaterialHandle h) {
        m_materials.push_back(h);
        return h;
    }

private:
    render::Renderer& m_renderer;
    std::vector<render::MeshHandle> m_meshes;
    std::vector<render::MaterialHandle> m_materials;
};

} // namespace exo::game
