#include "model_mesh.h"

#include <cstring>
#include <map>

namespace exo::game {

static_assert(sizeof(ModelVertex) == sizeof(shader::Vertex));

Result<render::MaterialHandle> loadModelMaterial(render::Renderer& renderer, const std::string& assetDirectory,
                                                 const std::string& name) {
    const std::string path = assetDirectory + "/materials/" + name + ".material";
    auto config = Config::load(path);
    if (!config) return Error{config.error()};
    auto definition = MaterialDef::fromConfig(*config);
    if (!definition) return Error{path + ": " + definition.error()};
    return renderer.addStreamedMaterial(*definition);
}

render::MeshData submeshData(const ModelLod& lod, const ModelSubmesh& submesh) {
    render::MeshData data;
    std::map<u32, u32> used; // vertex of the level to vertex of this part
    for (u32 i = 0; i < submesh.indexCount; ++i) {
        const u32 from = lod.indices[submesh.firstIndex + i];
        const auto [it, isNew] = used.try_emplace(from, static_cast<u32>(data.vertices.size()));
        if (isNew) {
            shader::Vertex v;
            std::memcpy(&v, &lod.vertices[from], sizeof(v));
            data.vertices.push_back(v);
        }
        data.indices.push_back(it->second);
    }
    return data;
}

} // namespace exo::game
