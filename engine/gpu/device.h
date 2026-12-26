#pragma once
// The GPU layer: device, memory, resources, pipelines, frames and presentation.
//
// Model
//   - One global descriptor set holds every sampled texture, storage texture and sampler ("bindless"). Shaders get
//     texture indices and 64-bit buffer addresses through push constants, so no pass ever builds descriptor sets.
//   - Resources are handles. destroy() is deferred until no frame in flight can use the resource.
//   - Synchronisation inside a frame belongs to the render graph; passes do not write barriers.
// Threading: main thread only, except the read-only accessors.
#include "core/handle.h"
#include "core/memory.h"
#include "core/pixel_format.h"
#include "core/result.h"
#include "gpu/vk.h"

#include <deque>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace exo {
class Window;
}

namespace exo::gpu {

inline constexpr u32 kFramesInFlight = 2;
inline constexpr u32 kPushConstantBytes = 128;
inline constexpr u32 kNoTexture = ~0u;
inline constexpr u32 kMaxSampled = 16384, kMaxStorage = 1024; // bindless array sizes
inline constexpr u32 kMaxTimings = 128;                       // GPU timing zones per frame

struct BufferTag;
struct TextureTag;
struct PipelineTag;
using BufferHandle = Handle<BufferTag>;
using TextureHandle = Handle<TextureTag>;
using PipelineHandle = Handle<PipelineTag>;

enum class MemoryKind : u8 {
    Gpu,     // device local
    Upload,  // CPU writes in order, GPU reads; mapped
    Readback // GPU writes, CPU reads; mapped
};

struct BufferDesc {
    u64 size = 0;
    MemoryKind memory = MemoryKind::Gpu;
    std::string name;
    friend bool operator==(const BufferDesc&, const BufferDesc&) = default;
};

struct Buffer {
    BufferDesc desc;
    VkBuffer buffer = VK_NULL_HANDLE;
    VmaAllocation allocation = nullptr;
    VkDeviceAddress address = 0;
    void* mapped = nullptr;
};

enum TextureUsage : u8 { Sampled = 1, Storage = 2, ColorTarget = 4, DepthTarget = 8 };

struct TextureDesc {
    u32 width = 1, height = 1, depth = 1;
    Format format = Format::RGBA8Unorm;
    u32 mips = 1, layers = 1;
    bool cube = false;
    u8 usage = TextureUsage::Sampled; // transfers are always allowed
    std::string name;
    friend bool operator==(const TextureDesc&, const TextureDesc&) = default;
};

struct Texture {
    TextureDesc desc;
    VkImage image = VK_NULL_HANDLE;
    VkImageView view = VK_NULL_HANDLE; // all mips and layers
    VmaAllocation allocation = nullptr;
    u64 bytes = 0;
    u32 sampledIndex = kNoTexture; // index into the bindless arrays
    u32 storageIndex = kNoTexture;
};

// Indices of the fixed samplers; must match shaders/common.glsl.
enum class Sampler : u32 {
    LinearRepeat,
    LinearClamp,
    NearestClamp,
    ShadowCompare, // passes where the reference depth is nearer than or equal to the stored one (reversed Z)
    Count
};

// DualSource: the shader's first output is added, and its second (location 0, index 1) multiplies what is there.
// Alpha is left 0.
enum class Blend : u8 { Opaque, Alpha, Additive, DualSource };
enum class Cull : u8 { None, Back, Front };

struct GraphicsPipelineDesc {
    std::string name;
    std::string vertexShader, fragmentShader; // e.g. "mesh.vert"; no fragment shader for depth only
    std::vector<Format> colorFormats;
    Format depthFormat = Format::Undefined;
    bool depthTest = true, depthWrite = true; // reversed Z: nearer is greater
    Cull cull = Cull::Back;
    Blend blend = Blend::Opaque;
    bool lines = false, wireframe = false;
    // For shadow maps. Clamping keeps casters in front of the near plane instead of clipping them.
    bool depthClamp = false;
    f32 depthBias = 0.0f, depthBiasSlope = 0.0f; // with reversed Z, negative pushes away from the viewer
};

struct Pipeline {
    VkPipeline pipeline = VK_NULL_HANDLE;
    VkPipelineBindPoint bindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
    GraphicsPipelineDesc graphics; // kept so shaders can be reloaded while running
    std::string computeShader;
    i64 shaderTime = 0;
};

struct DeviceCaps {
    std::string name, driver;
    u32 vendorId = 0, apiVersion = 0;
    bool discrete = false;
    bool software = false; // CPU rasteriser: results show correctness, never performance
    u64 deviceLocalBytes = 0;
    // Optional features, enabled when present.
    bool rayQuery = false, rayTracingPipeline = false, meshShader = false, memoryBudget = false, wireframe = false;
    bool depthClamp = false;
    bool asyncComputeQueue = false, transferQueue = false;
    f32 timestampPeriodNs = 0; // 0: no GPU timing
    f32 maxAnisotropy = 1;
};

struct DeviceDesc {
    Window* window = nullptr; // null: headless
    bool validation = false;
    bool vsync = true;
    std::string shaderDirectory;
    std::string pipelineCachePath; // empty: not saved
    std::string preferredGpu;      // substring of a device name
};

struct GpuTiming {
    std::string name;
    f64 milliseconds;
};

class Device;

// Records commands; thin on purpose, so every GPU command is visible at the call site.
class CommandList {
public:
    CommandList() = default;
    CommandList(Device& device, VkCommandBuffer cmd) : m_device(&device), m_cmd(cmd) {}

    void bind(PipelineHandle pipeline);
    template <typename T> void push(const T& constants) {
        static_assert(sizeof(T) <= kPushConstantBytes && std::is_trivially_copyable_v<T>);
        pushBytes(&constants, sizeof(T));
    }
    void dispatch(u32 x, u32 y = 1, u32 z = 1) { vkCmdDispatch(m_cmd, x, y, z); }
    // Groups needed to cover an image with local_size 8x8.
    void dispatchPixels(u32 width, u32 height) { dispatch((width + 7) / 8, (height + 7) / 8); }
    void draw(u32 vertices, u32 instances = 1) { vkCmdDraw(m_cmd, vertices, instances, 0, 0); }
    void bindIndexBuffer(BufferHandle buffer);
    void drawIndexed(u32 indices, u32 firstInstance = 0) { vkCmdDrawIndexed(m_cmd, indices, 1, 0, 0, firstInstance); }
    void drawIndexedIndirectCount(BufferHandle commands, BufferHandle count, u32 maxDraws, u64 commandOffset = 0,
                                  u64 countOffset = 0);
    // Restricts drawing to part of the target, with +Y up as for a whole target. Used for atlases.
    void setViewport(ivec2 origin, uvec2 size);
    void fill(BufferHandle buffer, u32 value, u64 offset = 0, u64 size = VK_WHOLE_SIZE);
    void copy(BufferHandle from, BufferHandle to, u64 fromOffset, u64 toOffset, u64 size);
    [[nodiscard]] VkCommandBuffer vk() const { return m_cmd; }

private:
    void pushBytes(const void* data, u32 size);
    Device* m_device = nullptr;
    VkCommandBuffer m_cmd = VK_NULL_HANDLE;
};

// Whether a SPIR-V file is all there. Drivers may hang or crash on one that was cut short.
[[nodiscard]] bool isCompleteSpirv(std::span<const u32> words);

class Device : NonCopyable {
public:
    static Result<std::unique_ptr<Device>> create(const DeviceDesc& desc);
    ~Device();

    [[nodiscard]] const DeviceCaps& caps() const { return m_caps; }

    // --- resources ---
    BufferHandle createBuffer(const BufferDesc& desc);
    TextureHandle createTexture(const TextureDesc& desc);
    void destroy(BufferHandle h);
    void destroy(TextureHandle h);
    [[nodiscard]] const Buffer& get(BufferHandle h) const;
    [[nodiscard]] const Texture& get(TextureHandle h) const;

    // Uploads are recorded ahead of the frame's other work and are visible to every shader stage.
    void upload(BufferHandle buffer, u64 offset, std::span<const std::byte> bytes);
    template <typename T> void upload(BufferHandle buffer, u64 offset, std::span<const T> items) {
        upload(buffer, offset, std::as_bytes(items));
    }
    // Leaves the level in the shader-read layout. Upload every level of a texture before sampling it.
    void upload(TextureHandle texture, u32 mip, u32 layer, std::span<const std::byte> bytes);

    // --- pipelines ---
    Result<PipelineHandle> createGraphicsPipeline(const GraphicsPipelineDesc& desc);
    Result<PipelineHandle> createComputePipeline(const std::string& shader);
    [[nodiscard]] const Pipeline& get(PipelineHandle h) const;
    // Rebuilds pipelines whose .spv files changed; a broken shader keeps the old pipeline. Returns the count.
    u32 reloadChangedShaders();

    // --- frames ---
    // Null when there is nothing to draw to (minimised); skip rendering that frame.
    CommandList* beginFrame();
    void endFrame(); // submits, and presents if there is a window
    void waitIdle();
    [[nodiscard]] u64 frameNumber() const { return m_frame; }
    [[nodiscard]] u32 frameSlot() const { return static_cast<u32>(m_frame % kFramesInFlight); }

    // --- presentation ---
    [[nodiscard]] bool headless() const { return m_window == nullptr; }
    [[nodiscard]] uvec2 swapchainSize() const { return m_swapchainSize; }
    // Copies `source` (in the transfer-source layout) to the window. Records nothing when headless.
    void blitToSwapchain(CommandList& cmd, TextureHandle source);
    void setVsync(bool vsync);

    // --- diagnostics ---
    u32 beginTiming(CommandList& cmd, const std::string& name);
    void endTiming(CommandList& cmd, u32 index);
    [[nodiscard]] const std::vector<GpuTiming>& gpuTimings() const { return m_timings; } // a few frames old
    struct MemoryUse {
        u64 used = 0, budget = 0; // device-local heaps, as reported by the driver
    };
    [[nodiscard]] MemoryUse memoryUse() const;
    [[nodiscard]] u32 validationErrors() const { return m_validationErrors; }

    // Raw access for the debug UI, upscaler SDKs and ray-tracing setup.
    struct Raw {
        VkInstance instance;
        VkPhysicalDevice physicalDevice;
        VkDevice device;
        VkQueue queue;
        u32 queueFamily;
        VmaAllocator allocator;
        VkPipelineLayout pipelineLayout;
        VkDescriptorSet bindlessSet;
        VkPipelineCache pipelineCache;
    };
    [[nodiscard]] Raw raw() const;

private:
    struct Frame {
        VkCommandPool pool = VK_NULL_HANDLE;
        VkCommandBuffer uploads = VK_NULL_HANDLE, main = VK_NULL_HANDLE;
        VkSemaphore acquired = VK_NULL_HANDLE;
        VkQueryPool queries = VK_NULL_HANDLE;
        std::vector<std::string> timingNames;
        CommandList list;
    };
    struct Pending {
        u64 frame; // safe to run once this frame has completed
        std::function<void()> destroy;
    };
    struct Staging {
        BufferHandle buffer;
        u64 offset;
    };

    Device() = default;
    Status createInstance(const DeviceDesc& desc);
    Status selectPhysicalDevice(const DeviceDesc& desc);
    Status createLogicalDevice();
    void createBindless();
    void createFrames();
    Status createSwapchain();
    void destroySwapchain();
    VkCommandBuffer uploadCommands();
    Staging stage(std::span<const std::byte> bytes);
    void collect(u64 completedFrame);
    void readTimings(Frame& f);
    Result<VkShaderModule> loadShader(const std::string& name) const;
    Result<VkPipeline> buildGraphics(const GraphicsPipelineDesc& desc) const;
    Result<VkPipeline> buildCompute(const std::string& shader) const;
    [[nodiscard]] i64 shaderTime(const Pipeline& p) const;
    void setName(VkObjectType type, u64 object, const std::string& name) const;
    static VKAPI_ATTR VkBool32 VKAPI_CALL onMessage(VkDebugUtilsMessageSeverityFlagBitsEXT severity,
                                                    VkDebugUtilsMessageTypeFlagsEXT type,
                                                    const VkDebugUtilsMessengerCallbackDataEXT* data, void* user);

    Window* m_window = nullptr;
    std::string m_shaderDirectory, m_pipelineCachePath;
    DeviceCaps m_caps;
    VkInstance m_instance = VK_NULL_HANDLE;
    VkDebugUtilsMessengerEXT m_messenger = VK_NULL_HANDLE;
    bool m_debugUtils = false;
    u32 m_validationErrors = 0;
    VkSurfaceKHR m_surface = VK_NULL_HANDLE;
    VkPhysicalDevice m_physical = VK_NULL_HANDLE;
    VkDevice m_device = VK_NULL_HANDLE;
    VkQueue m_queue = VK_NULL_HANDLE;
    u32 m_queueFamily = 0;
    VmaAllocator m_allocator = nullptr;

    VkDescriptorSetLayout m_setLayout = VK_NULL_HANDLE;
    VkDescriptorPool m_descriptorPool = VK_NULL_HANDLE;
    VkDescriptorSet m_set = VK_NULL_HANDLE;
    VkPipelineLayout m_pipelineLayout = VK_NULL_HANDLE;
    VkPipelineCache m_pipelineCache = VK_NULL_HANDLE;
    std::vector<VkSampler> m_samplers;
    std::vector<u32> m_freeSampled, m_freeStorage;
    u32 m_nextSampled = 0, m_nextStorage = 0;

    HandlePool<Buffer, BufferTag> m_buffers;
    HandlePool<Texture, TextureTag> m_textures;
    HandlePool<Pipeline, PipelineTag> m_pipelines;
    std::deque<Pending> m_pending;

    Frame m_frames[kFramesInFlight];
    VkSemaphore m_timeline = VK_NULL_HANDLE; // value N: frame N finished
    u64 m_frame = 0;                         // the frame being recorded; the first is 1
    bool m_uploadsOpen = false;
    struct Written {
        VkBuffer buffer;
        u64 offset, size;
    };
    std::vector<Written> m_written; // by buffer uploads since the last barrier between copies
    bool m_recording = false;
    BufferHandle m_stagingChunk;
    u64 m_stagingUsed = 0;
    std::vector<GpuTiming> m_timings;

    VkSwapchainKHR m_swapchain = VK_NULL_HANDLE;
    std::vector<VkImage> m_swapImages;
    std::vector<VkSemaphore> m_rendered; // one per swapchain image
    uvec2 m_swapchainSize{0}, m_swapExtent{0};
    u32 m_swapIndex = 0;
    bool m_vsync = true, m_swapchainDirty = false;
};

} // namespace exo::gpu
