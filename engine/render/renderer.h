#pragma once
// Turns a RenderScene into an image. Owns the frame's passes; other systems add theirs through addSceneHook.
#include "assets/material_def.h"
#include "render/camera.h"
#include "render/frame_buffer.h"
#include "render/mesh_pool.h"
#include "render/render_graph.h"
#include "render/shadows.h"
#include "render/terrain_renderer.h"
#include "render/water_renderer.h"
#include "render/texture_streamer.h"

#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace exo::render {

struct MaterialTextures {
    gpu::TextureHandle baseColor, normal, orm, height; // any may be empty
};

struct MeshInstance {
    MeshHandle mesh;
    MaterialHandle material;
    dvec3 position{0.0}; // in the camera's frame
    quat orientation{1.0f, 0.0f, 0.0f, 0.0f};
    vec3 scale{1.0f};
    u32 entity = 0;
};

enum class DebugView : u32 { Off, BaseColor, Normal, Roughness, Metallic, Occlusion, SunVisibility, Count };

// The air around a planet. The defaults are Earth's. With `groundRadius` 0, a scene with terrain gets air around that
// planet and other scenes get none.
struct AtmosphereDesc {
    bool enabled = true;
    dvec3 center{0.0};      // of the planet, in the camera's frame
    f64 groundRadius = 0.0; // metres; sea level
    f32 height = 100000.0f; // metres above the ground
    vec3 rayleighScattering{5.802e-6f, 13.558e-6f, 33.1e-6f}; // per metre at the ground
    f32 rayleighScaleHeight = 8000.0f;
    f32 mieScattering = 3.996e-6f;
    f32 mieAbsorption = 4.4e-6f;
    f32 mieScaleHeight = 1200.0f;
    f32 miePhaseG = 0.8f;
    vec3 ozoneAbsorption{0.650e-6f, 1.881e-6f, 0.085e-6f};
    f32 ozoneHeight = 25000.0f;
    f32 ozoneHalfWidth = 15000.0f;
    f32 groundAlbedo = 0.3f;
};

// Clouds in a layer around the planet that has the air. Their shapes are computed from noise, like the terrain's.
struct CloudDesc {
    bool enabled = true;
    f32 base = 1500.0f;       // metres above the ground radius
    f32 top = 4500.0f;
    f32 coverage = 0.4f;      // 0..1, roughly how much of the sky is covered
    f32 extinction = 0.03f;   // per metre in the thick of a cloud
    vec3 wind{8.0f, 0.0f, 3.0f}; // metres a second, in the planet's frame
};

// The look of the finished picture, applied with the tone curve.
struct ColorGrade {
    vec3 tint{1.0f};        // multiplies the picture before the curve
    f32 saturation = 1.0f;  // 1 is unchanged
    f32 shadowLift = 0.0f;  // raises the dark end of the finished picture, 0..0.1
};

// Everything needed for one frame, rebuilt every frame. All positions are doubles in the camera's reference frame.
struct RenderScene {
    Camera camera;
    vec3 sunDirection{0.0f, 1.0f, 0.0f}; // towards the sun
    vec3 sunIlluminance{120000.0f};      // lux
    f32 sunAngularRadius = 0.00465f;     // radians; the sun seen from Earth
    vec3 ambientLuminance{0.0f};         // cd/m^2, uniform; used where there is no atmosphere
    AtmosphereDesc atmosphere;           // with air, sunIlluminance is what arrives above it
    CloudDesc clouds;                    // drawn only where there is air
    f32 exposureEv100 = 15.0f;           // 15 is a sunny day
    f32 lamp = 0.0f;                     // candela of a lamp carried at the camera
    bool stars = false;                  // stars even where there is no air
    ColorGrade grade;
    f64 time = 0.0;
    std::vector<MeshInstance> instances;
    TerrainScene terrain;
    WaterScene water;

    struct Line {
        dvec3 from, to;
        vec4 color;
    };
    std::vector<Line> debugLines;
    void debugLine(const dvec3& from, const dvec3& to, vec4 color) { debugLines.push_back({from, to, color}); }
    void clear() {
        instances.clear();
        terrain.items.clear();
        water.items.clear();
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
    // Temporal anti-aliasing: blends each frame with the ones before it. Costs two HDR images the size of the screen
    // (8 bytes a pixel each: 63 MiB at 2560x1600) and one compute pass. Off in debug views.
    bool antiAliasing = true;
    // Ray-marched at half the width and height: one compute pass and one HDR image a quarter of the screen's size
    // (8 MiB at 2560x1600). Off in debug views.
    bool clouds = true;
    // Ground-truth ambient occlusion: dims sky and ambient light in corners and under things. Traced at half the width
    // and height: one compute pass and one 8-bit image a quarter of the screen's size (1 MiB at 2560x1600). Off in
    // debug views.
    bool ambientOcclusion = true;
    f32 occlusionRadius = 2.0f; // metres
    ShadowSettings shadows;
};

struct RenderStats {
    u32 instances = 0;      // submitted
    u32 drawnInstances = 0; // after culling; a few frames old, like every "drawn" number
    u64 submittedTriangles = 0;
    u32 terrainPatches = 0, drawnTerrainPatches = 0;
    u32 waterPatches = 0; // drawn
    u64 drawnTerrainTriangles = 0;
    u32 shadowDraws = 0; // meshes and patches, all cascades together
    u32 drawCalls = 0;   // indirect draw commands issued by the CPU
};

class Renderer : NonCopyable {
public:
    static Result<std::unique_ptr<Renderer>> create(gpu::Device& device, JobSystem* jobs = nullptr);
    ~Renderer();

    [[nodiscard]] MeshPool& meshes() { return *m_meshes; }
    [[nodiscard]] TerrainRenderer& terrain() { return *m_terrain; }
    [[nodiscard]] WaterRenderer& water() { return *m_water; }
    [[nodiscard]] TextureStreamer& textures() { return *m_textures; }
    MaterialHandle addMaterial(const MaterialDef& def, const MaterialTextures& textures = {});
    // Loads the textures that `def` names, at the detail the view needs. Until they arrive, and if a file is missing,
    // the surface is plain: `fallbackColor` (linear) if given, else `def.baseColor` darkened to a middle grey because it
    // was meant to multiply a photograph.
    MaterialHandle addStreamedMaterial(const MaterialDef& def, const std::optional<vec3>& fallbackColor = {});
    void updateMaterial(MaterialHandle h, const MaterialDef& def, const MaterialTextures& textures = {});
    void removeMaterial(MaterialHandle h);
    [[nodiscard]] size_t materialCount() const { return m_materials.size(); }

    using SceneHook = std::function<void(RenderGraph&, const SceneTargets&)>;
    void addSceneHook(SceneHook hook) { m_hooks.push_back(std::move(hook)); }

    using OverlayHook = std::function<void(PassContext&)>; // draws into the finished 8-bit image, e.g. debug UI
    void setOverlay(OverlayHook hook) { m_overlay = std::move(hook); }

    // Between Device::beginFrame and endFrame.
    void render(gpu::CommandList& cmd, const RenderScene& scene, uvec2 size);

    // Saves the next rendered image as PNG once the GPU has finished it.
    void requestScreenshot(std::string path);
    // Hands the next rendered image to `done` instead: RGBA8, sRGB-encoded, rows from the top.
    using CaptureCallback = std::function<void(uvec2 size, std::span<const u8> pixels)>;
    void requestCapture(CaptureCallback done) { m_captureRequest = std::move(done); }
    void finishScreenshots(bool wait); // called every frame; `wait` before shutdown

    RenderSettings settings;
    [[nodiscard]] const RenderStats& stats() const { return m_stats; }
    [[nodiscard]] const RenderGraph& graph() const { return m_graph; }

    static constexpr Format kHdrFormat = Format::RGBA16Float;
    static constexpr Format kDepthFormat = Format::D32Float;
    static constexpr Format kOutputFormat = Format::RGBA8Unorm;

private:
    explicit Renderer(gpu::Device& device)
        : m_device(device), m_graph(&device), m_frameData(device, "frame data"), m_instances(device, "instances"),
          m_lines(device, "debug lines") {}
    struct MaterialRecord {
        MaterialDef def;
        MaterialTextures textures;
        bool isStreamed = false;
        StreamedTextureId streamed[4]; // base colour, normal, orm, height
        f32 nearest = 0.0f;            // metres to the closest use this frame
        bool dirty = true;             // the GPU copy is out of date; written once per frame, in render()
        std::optional<vec3> fallbackColor = {};
    };
    void uploadMaterials();
    // Makes or drops the history images. Returns whether this frame has a usable one.
    bool prepareHistory(const Camera& camera, uvec2 size, bool wanted);
    void streamTextures(const RenderScene& scene, const TerrainRenderer::Prepared& terrain, f32 pixelsPerRadian);

    struct Screenshot {
        CaptureCallback done;
        gpu::BufferHandle buffer;
        uvec2 size;
        u64 frame;
    };

    gpu::Device& m_device;
    RenderGraph m_graph;
    std::unique_ptr<MeshPool> m_meshes;
    std::unique_ptr<TerrainRenderer> m_terrain;
    std::unique_ptr<WaterRenderer> m_water;
    std::unique_ptr<TextureStreamer> m_textures;
    HandlePool<MaterialRecord, MaterialTag> m_materials;
    gpu::BufferHandle m_materialBuffer;
    FrameBuffer m_frameData, m_instances, m_lines;
    gpu::BufferHandle m_countReadback[gpu::kFramesInFlight];
    gpu::PipelineHandle m_cull, m_mesh, m_meshWire, m_meshShadow, m_line, m_tonemap;
    gpu::PipelineHandle m_foliage, m_foliageShadow; // cut-out and two-sided meshes
    gpu::PipelineHandle m_transmittance, m_multiScattering, m_skyLight, m_atmosphere;
    gpu::TextureHandle m_airTables[3]; // transmittance, multiple scattering, sky light
    shader::Atmosphere m_air{};        // what the tables were made for
    bool m_airReady = false;
    gpu::PipelineHandle m_antiAlias, m_clouds, m_occlusion;
    gpu::TextureHandle m_history[2];
    uvec2 m_historySize{0};
    u32 m_historyFrames = 0; // resolved in a row; 0 means the history holds nothing
    mat4 m_previousViewProjection{1.0f};
    dvec3 m_previousCamera{0.0};
    FrameId m_previousFrame;
    gpu::PipelineHandle m_terrainPipeline, m_terrainWire, m_terrainShadow, m_waterPipeline;
    std::vector<SceneHook> m_hooks;
    OverlayHook m_overlay;
    CaptureCallback m_captureRequest;
    std::vector<Screenshot> m_screenshots;
    RenderStats m_stats;
};

} // namespace exo::render
