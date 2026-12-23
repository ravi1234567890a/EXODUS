#include "scenery.h"

#include "assets/model.h"
#include "core/log.h"

#include <algorithm>
#include <cstring>
#include <map>
#include <sstream>

namespace exo::game {
namespace {

// Scenery's share of the mesh pool, which everything else uses too.
constexpr size_t kMaxVertices = 3'000'000, kMaxIndices = 12'000'000;

static_assert(sizeof(ModelVertex) == sizeof(shader::Vertex));

Result<render::MaterialHandle> loadMaterial(render::Renderer& renderer, const std::string& assetDirectory,
                                            const std::string& name) {
    const std::string path = assetDirectory + "/materials/" + name + ".material";
    auto config = Config::load(path);
    if (!config) return Error{config.error()};
    auto definition = MaterialDef::fromConfig(*config);
    if (!definition) return Error{path + ": " + definition.error()};
    return renderer.addStreamedMaterial(*definition);
}

std::vector<std::string> list(const std::string& text) {
    std::vector<std::string> out;
    std::istringstream in(text);
    for (std::string word; std::getline(in >> std::ws, word, ',');) {
        while (!word.empty() && word.back() == ' ') word.pop_back();
        if (!word.empty()) out.push_back(word);
    }
    return out;
}

} // namespace

Result<std::unique_ptr<Scenery>> Scenery::create(render::Renderer& renderer, streaming::Scheduler& scheduler,
                                                 const PlanetSurface& surface,
                                                 const std::string& assetDirectory) {
    auto rules = scatter::Rules::load(assetDirectory + "/scatter/earthlike.scatter");
    if (!rules) return Error{rules.error()};
    auto mapping = Config::load(assetDirectory + "/scatter/earthlike.models");
    if (!mapping) return Error{mapping.error()};

    std::unique_ptr<Scenery> scenery(new Scenery(scheduler));
    scenery->m_shapes.resize(rules->kinds.size());
    scenery->m_parts.resize(rules->kinds.size());
    scenery->m_solid.resize(rules->kinds.size());
    size_t vertices = 0, indices = 0;
    std::map<std::string, render::MaterialHandle> materials;

    for (size_t k = 0; k < rules->kinds.size(); ++k) {
        const std::string& kind = rules->kinds[k].name;
        scenery->m_shapes[k].scale = mapping->getFloat(kind + ".scale", 1.0);
        const bool solid = mapping->getBool(kind + ".solid", false);
        for (const std::string& name : list(mapping->getString(kind + ".models"))) {
            auto model = loadModel(assetDirectory + "/models/" + name + ".emodel");
            if (!model) {
                LOG_WARN("scenery", "{} is not drawn with {}: {}", kind, name, model.error());
                continue;
            }
            std::vector<render::MaterialHandle> handles;
            for (const std::string& material : model->materials) {
                if (!materials.contains(material)) {
                    auto handle = loadMaterial(renderer, assetDirectory, material);
                    if (!handle) {
                        LOG_WARN("scenery", "{} is not drawn with {}: {}", kind, name, handle.error());
                        break;
                    }
                    materials.emplace(material, *handle);
                }
                handles.push_back(materials.at(material));
            }
            if (handles.size() != model->materials.size()) continue;
            for (const ModelVariant& variant : model->variants) {
                scatter::Shape shape;
                shape.radius = glm::length(glm::max(glm::abs(variant.boundsMin), glm::abs(variant.boundsMax)));
                Lods lods;
                for (const ModelLod& lod : variant.lods) {
                    std::vector<Part> parts;
                    for (const ModelSubmesh& submesh : lod.submeshes) {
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
                        vertices += data.vertices.size();
                        indices += data.indices.size();
                        if (vertices > kMaxVertices || indices > kMaxIndices)
                            return Error{"scenery models need more than their share of the mesh pool"};
                        auto mesh = renderer.meshes().add(data);
                        if (!mesh) return Error{mesh.error()};
                        parts.push_back({*mesh, handles.at(submesh.material)});
                    }
                    shape.lodErrors.push_back(lod.error);
                    shape.lodParts.push_back(static_cast<u32>(parts.size()));
                    lods.push_back(std::move(parts));
                }
                if (solid) {
                    const vec3 reach = glm::max(glm::abs(variant.boundsMin), glm::abs(variant.boundsMax));
                    // A little inside the widest point: rocks are not cylinders.
                    scenery->m_solid[k].push_back(vec2(0.8f * std::max(reach.x, reach.z), variant.boundsMax.y));
                }
                scenery->m_shapes[k].variants.push_back(std::move(shape));
                scenery->m_parts[k].push_back(std::move(lods));
            }
        }
    }
    LOG_INFO("scenery", "{} vertices and {} triangles of models", vertices, indices / 3);

    auto placer = std::make_shared<scatter::Placer>(surface, std::move(*rules));
    scenery->m_streamer = std::make_unique<scatter::ScatterStreamer>(scheduler, std::move(placer));
    return scenery;
}

void Scenery::draw(render::RenderScene& scene, f64 pixelsPerRadian) {
    m_held.clear();
    m_cells.clear();
    for (const auto& layer : m_streamer->layers())
        for (const streaming::Request& request : layer.requests)
            if (auto cell = m_scheduler.find(layer.handle, request.id).content) {
                m_cells.push_back(cell.get());
                m_held.push_back(std::move(cell));
            }
    scatter::selectVisible(m_cells, collected, m_shapes, scene.camera.position, pixelsPerRadian, view, m_visible);
    for (const scatter::Visible& object : m_visible)
        for (const Part& part : m_parts[object.kind][object.variant][object.lod]) {
            render::MeshInstance i;
            i.mesh = part.mesh;
            i.material = part.material;
            i.position = object.position;
            i.orientation = object.rotation;
            i.scale = vec3(object.scale);
            scene.instances.push_back(i);
        }
}

void Scenery::solidsNear(const dvec3& position, f64 radius, std::vector<scatter::Solid>& out) const {
    for (const scatter::ScatterCell* cell : m_cells)
        for (const scatter::Instance& instance : cell->instances) {
            const std::vector<vec2>& variants = m_solid[instance.kind];
            if (variants.empty() || collected.contains(instance.id)) continue;
            const dvec3 at = cell->origin + dvec3(instance.position);
            const size_t variant = mix64(instance.id) % variants.size(); // as selectVisible picks it
            const vec2 size = variants[variant] * static_cast<f32>(m_shapes[instance.kind].scale) * instance.scale;
            if (glm::distance(at, position) < radius + size.x) out.push_back({at, size.x, size.y});
        }
}

} // namespace exo::game
