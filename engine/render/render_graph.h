#pragma once
// Render graph: passes declare what they read and write; the graph removes unused passes, inserts every barrier and
// supplies transient textures and buffers.
//
//   auto hdr = graph.createTexture({w, h, 1, Format::RGBA16Float, .name = "hdr"});
//   graph.addPass("scene", PassKind::Graphics,
//       [&](PassBuilder& p) { p.color(hdr, LoadOp::Clear); p.depth(depth, LoadOp::Clear); },
//       [=](PassContext& c) { c.cmd.bind(...); c.cmd.draw(3); });
//
// Rules
//   - A pass touches only what it declared. Declare every access, including indirect arguments.
//   - One pass uses a resource in one way. To read and write a storage resource, declare StorageReadWrite.
//   - Passes run in the order they were added.
#include "gpu/device.h"

#include <functional>
#include <string>
#include <vector>

namespace exo::render {

struct TextureRef {
    u32 id = ~0u;
};
struct BufferRef {
    u32 id = ~0u;
};

enum class PassKind : u8 { Graphics, Compute, Transfer };
enum class LoadOp : u8 { Load, Clear, Discard };

enum class Access : u8 {
    None,
    ColorTarget,
    DepthTarget,
    DepthTestOnly, // bound as depth, not written
    SampledGraphics,
    SampledCompute,
    StorageRead,      // compute
    StorageWrite,     // compute; previous contents are not needed
    StorageReadWrite, // compute
    ShaderReadGraphics, // buffer read by vertex or fragment shaders
    IndirectRead,       // draw arguments and counts
    IndexRead,
    TransferRead,
    TransferWrite,
};

struct AccessInfo {
    VkPipelineStageFlags2 stages;
    VkAccessFlags2 access;
    VkImageLayout layout;
    bool writes;
};
[[nodiscard]] AccessInfo accessInfo(Access a);

class PassBuilder;
struct PassContext;
using PassSetup = std::function<void(PassBuilder&)>;
using PassExecute = std::function<void(PassContext&)>;

struct ColorAttachment {
    TextureRef texture;
    LoadOp load;
    vec4 clear;
};
struct DepthAttachment {
    TextureRef texture;
    LoadOp load = LoadOp::Load;
    bool write = true;
};

// The barriers and pass order, computed without a GPU so tests can check them.
struct CompiledGraph {
    struct Barrier {
        bool texture;
        u32 resource;
        VkPipelineStageFlags2 srcStages, dstStages;
        VkAccessFlags2 srcAccess, dstAccess;
        VkImageLayout oldLayout, newLayout;
    };
    struct Step {
        u32 pass;
        std::vector<Barrier> barriers; // issued before the pass
    };
    std::vector<Step> steps;
    std::vector<Barrier> finalBarriers; // bring imported textures to their agreed final use
    std::vector<std::string> culled;
};

class RenderGraph : NonCopyable {
public:
    explicit RenderGraph(gpu::Device* device) : m_device(device) {} // null only in tests, which never execute
    ~RenderGraph();

    // Clears passes and resources from the previous frame.
    void begin();

    TextureRef createTexture(gpu::TextureDesc desc); // usage flags are derived from the declared accesses
    BufferRef createBuffer(gpu::BufferDesc desc);
    // `current` is how the resource was last used; `final` how it must be left. Access::None as `current` means the
    // contents are not needed.
    TextureRef importTexture(const std::string& name, gpu::TextureHandle h, Access current, Access final);
    BufferRef importBuffer(const std::string& name, gpu::BufferHandle h);

    void addPass(const std::string& name, PassKind kind, const PassSetup& setup, PassExecute execute);

    [[nodiscard]] Result<CompiledGraph> compile() const;
    // Compiles, allocates transients and records everything.
    void execute(gpu::CommandList& cmd);

    [[nodiscard]] const gpu::TextureDesc& desc(TextureRef r) const { return m_textures[r.id].desc; }
    [[nodiscard]] const std::vector<std::string>& lastPasses() const { return m_lastPasses; }

private:
    friend class PassBuilder;
    friend struct PassContext;
    struct TextureNode {
        gpu::TextureDesc desc;
        gpu::TextureHandle handle;
        bool imported = false;
        Access initial = Access::None, final = Access::None;
    };
    struct BufferNode {
        gpu::BufferDesc desc;
        gpu::BufferHandle handle;
        bool imported = false;
    };
    struct Use {
        bool texture;
        u32 resource;
        Access access;
        bool needsContents; // reads what is already there
    };
    struct Pass {
        std::string name;
        PassKind kind;
        std::vector<Use> uses;
        std::vector<ColorAttachment> colors;
        DepthAttachment depth;
        bool sideEffect = false;
        PassExecute execute;
    };
    template <typename DescT, typename H> struct Pooled {
        DescT desc;
        H handle;
        u64 lastUsed = 0;
    };
    void allocateTransients(const CompiledGraph& compiled);
    void recordPass(gpu::CommandList& cmd, const Pass& pass);
    void recordBarriers(gpu::CommandList& cmd, const std::vector<CompiledGraph::Barrier>& barriers) const;

    gpu::Device* m_device;
    std::vector<TextureNode> m_textures;
    std::vector<BufferNode> m_buffers;
    std::vector<Pass> m_passes;
    std::vector<Pooled<gpu::TextureDesc, gpu::TextureHandle>> m_texturePool;
    std::vector<Pooled<gpu::BufferDesc, gpu::BufferHandle>> m_bufferPool;
    std::vector<std::string> m_lastPasses;
    u64 m_frame = 0;
};

class PassBuilder {
public:
    void color(TextureRef t, LoadOp load, vec4 clear = vec4(0.0f));
    void depth(TextureRef t, LoadOp load);  // clears to 0, which is infinitely far with reversed Z
    void depthTestOnly(TextureRef t);
    void use(TextureRef t, Access access);
    void use(BufferRef b, Access access);
    void sideEffect() { m_pass.sideEffect = true; } // keep this pass even if nothing reads its output

private:
    friend class RenderGraph;
    explicit PassBuilder(RenderGraph::Pass& pass) : m_pass(pass) {}
    RenderGraph::Pass& m_pass;
};

struct PassContext {
    gpu::CommandList& cmd;
    gpu::Device& device;
    const RenderGraph& graph;
    uvec2 renderSize{0}; // graphics passes: size of the attachments

    [[nodiscard]] gpu::TextureHandle texture(TextureRef r) const { return graph.m_textures[r.id].handle; }
    [[nodiscard]] gpu::BufferHandle buffer(BufferRef r) const { return graph.m_buffers[r.id].handle; }
    [[nodiscard]] u32 sampled(TextureRef r) const { return device.get(texture(r)).sampledIndex; }
    [[nodiscard]] u32 storage(TextureRef r) const { return device.get(texture(r)).storageIndex; }
    [[nodiscard]] u64 address(BufferRef r) const { return device.get(buffer(r)).address; }
};

} // namespace exo::render
