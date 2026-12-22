#pragma once
// Turns a RenderScene into an image. Owns the frame's passes; other systems add theirs through addSceneHook.
#include "assets/material_def.h"
#include "render/camera.h"
#include "render/mesh_pool.h"
#include "render/render_graph.h"

#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace exo::render {

struct MaterialTag;
using MaterialHandle = Handle<MaterialTag>;

struct MaterialTextures {
    gpu::TextureHandle baseColor, normal, orm; // any may be empty
};

struct MeshInstance {
    MeshHandle mesh;
    MaterialHandle material;
    dvec3 position{0.0}; // in the camera's frame
    quat orientation{1.0f, 0.0f, 0.0f, 0.0f};
    vec3 scale{1.0f};
    u32 entity = 0;
};

enum class DebugView : u32 { Off, BaseColor, Normal, Roughness, Metallic, Occlusion, Count };

// Everything needed for one frame, rebuilt every frame. All positions are doubles in the camera's reference frame.
struct RenderScene {
    Camera camera;
    vec3 sunDirection{0.0f, 1.0f, 0.0f}; // towards the sun
    vec3 sunIlluminance{120000.0f};      // lux
    vec3 ambientLuminance{0.0f};         // cd/m^2, until the atmosphere supplies sky light
    f32 exposureEv100 = 15.0f;           // 15 is a sunny day
    f64 time = 0.0;
    std::vector<MeshInstance> instances;

    struct Line {
        dvec3 from, to;
        vec4 color;
    };
    std::vector<Line> debugLines;
    void debugLine(const dvec3& from, const dvec3& to, vec4 color) { debugLines.push_back({from, to, color}); }
    void clear() {
        instances.clear();
        debugLines.clear();
    }
};

// What a hook can read and draw into, after opaque meshes and before tone mapping.
struct SceneTargets {
    TextureRef hdr, depth;
    u64 frameData; // address of shader::FrameData
    uvec2 size;
};

struct RenderSettings {
    DebugView debugView = DebugView::Off;
    bool gpuCulling = true;
    bool wireframe = false;
};

struct RenderStats {
    u32 instances = 0;      // submitted
    u32 drawnInstances = 0; // after culling; a few frames old
    u64 submittedTriangles = 0;
};

class Renderer : NonCopyable {
public:
    static Result<std::unique_ptr<Renderer>> create(gpu::Device& device);
    ~Renderer();

    [[nodiscard]] MeshPool& meshes() { return *m_meshes; }
    MaterialHandle addMaterial(const MaterialDef& def, const MaterialTextures& textures = {});
    void updateMaterial(MaterialHandle h, const MaterialDef& def, const MaterialTextures& textures = {});
    void removeMaterial(MaterialHandle h);

    using SceneHook = std::function<void(RenderGraph&, const SceneTargets&)>;
    void addSceneHook(SceneHook hook) { m_hooks.push_back(std::move(hook)); }

    using OverlayHook = std::function<void(PassContext&)>; // draws into the finished 8-bit image, e.g. debug UI
    void setOverlay(OverlayHook hook) { m_overlay = std::move(hook); }

    // Between Device::beginFrame and endFrame.
    void render(gpu::CommandList& cmd, const RenderScene& scene, uvec2 size);

    // Saves the next rendered image as PNG once the GPU has finished it.
    void requestScreenshot(std::string path) { m_screenshotPath = std::move(path); }
    void finishScreenshots(bool wait); // called every frame; `wait` before shutdown

    RenderSettings settings;
    [[nodiscard]] const RenderStats& stats() const { return m_stats; }
    [[nodiscard]] const RenderGraph& graph() const { return m_graph; }

    static constexpr Format kHdrFormat = Format::RGBA16Float;
    static constexpr Format kDepthFormat = Format::D32Float;
    static constexpr Format kOutputFormat = Format::RGBA8Unorm;

private:
    explicit Renderer(gpu::Device& device) : m_device(device), m_graph(&device) {}
    // Grows as needed; one copy per frame in flight, written by the CPU.
    struct FrameBuffer {
        gpu::BufferHandle handle[gpu::kFramesInFlight];
    };
    void* writable(FrameBuffer& b, u64 bytes, const char* name, u64* address);
    void uploadMaterial(MaterialHandle h, const MaterialDef& def, const MaterialTextures& textures);

    struct Screenshot {
        std::string path;
        gpu::BufferHandle buffer;
        uvec2 size;
        u64 frame;
    };

    gpu::Device& m_device;
    RenderGraph m_graph;
    std::unique_ptr<MeshPool> m_meshes;
    struct NoData {};
    HandlePool<NoData, MaterialTag> m_materials;
    gpu::BufferHandle m_materialBuffer;
    FrameBuffer m_frameData, m_instances, m_lines, m_countReadback;
    gpu::PipelineHandle m_cull, m_mesh, m_meshWire, m_line, m_tonemap;
    std::vector<SceneHook> m_hooks;
    OverlayHook m_overlay;
    std::string m_screenshotPath;
    std::vector<Screenshot> m_screenshots;
    RenderStats m_stats;
};

} // namespace exo::render
