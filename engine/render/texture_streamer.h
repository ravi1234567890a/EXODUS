#pragma once
// Keeps material textures on the GPU at the size they are needed, within a memory budget.
//
// A texture is first loaded small, then reloaded larger when something close enough to the camera uses it, and made
// smaller again only when its memory is needed elsewhere. Files are read on streaming jobs.
//
//   auto id = streamer.acquire("textures/rock_face_03/albedo.ktx2");
//   streamer.want(id, 2048, priority);            // every frame it is in use
//   for (auto changed : streamer.update()) ...    // its index has changed: update materials
//   u32 index = streamer.sampledIndex(id);        // gpu::kNoTexture until something is loaded
#include "assets/texture_data.h"
#include "gpu/device.h"
#include "jobs/jobs.h"

#include <functional>
#include <memory>
#include <mutex>
#include <span>
#include <string>
#include <unordered_map>
#include <vector>

namespace exo::render {

struct StreamedTextureTag;
using StreamedTextureId = Handle<StreamedTextureTag>;

inline constexpr u32 kSmallestTexture = 128; // side length that is always kept, about 22 KB in BC7

// --- policy, separate so that tests need no GPU ---

struct TextureDemand {
    u32 full = kSmallestTexture; // side length of the file's largest level
    u32 resident = 0;            // on the GPU now
    u32 wanted = 0;              // 0: not in use
    f32 priority = 0.0f;         // larger is more important
    f64 bytesPerTexel = 1.0;
};
[[nodiscard]] u64 textureBytes(u32 size, f64 bytesPerTexel); // with all smaller levels
// Side length for every texture. Each gets at least kSmallestTexture; the rest of the budget goes where the picture
// lacks most detail. Textures larger than needed stay while there is room, which avoids reloading.
[[nodiscard]] std::vector<u32> planTextures(std::span<const TextureDemand> demands, u64 budget);

// Side length at which a texel is no larger than a pixel, for a texture that covers `tileMetres` and is seen from
// `distance` metres.
[[nodiscard]] u32 wantedTextureSize(f32 tileMetres, f32 distance, f32 pixelsPerRadian);

// --- streamer ---

struct TextureStreamerStats {
    u32 textures = 0, loading = 0, failed = 0;
    u64 residentBytes = 0, budget = 0;
    u64 loads = 0; // total
};

class TextureStreamer : NonCopyable {
public:
    // Returns the levels of `path` that are no larger than maxSize. Called on worker threads.
    using Loader = std::function<Result<TextureData>(const std::string& path, u32 maxSize)>;

    // Without a job system, files are read on the calling thread.
    TextureStreamer(gpu::Device& device, JobSystem* jobs, Loader loader = loadTextureUpTo);
    ~TextureStreamer();

    [[nodiscard]] StreamedTextureId acquire(const std::string& path); // the same path shares one texture
    void release(StreamedTextureId id);                               // once per acquire

    void want(StreamedTextureId id, u32 size, f32 priority); // the largest request of a frame counts
    // Between beginFrame and endFrame, after the frame's requests. Returns textures whose index changed.
    const std::vector<StreamedTextureId>& update();

    [[nodiscard]] u32 sampledIndex(StreamedTextureId id) const;
    [[nodiscard]] u32 residentSize(StreamedTextureId id) const; // 0 if nothing is loaded
    [[nodiscard]] bool failed(StreamedTextureId id) const;
    [[nodiscard]] TextureStreamerStats stats();

    void setBudget(u64 bytes) { m_budget = bytes; }
    void setRoot(std::string directory) { m_root = std::move(directory); } // relative paths start here

    static Result<TextureData> loadTextureUpTo(const std::string& path, u32 maxSize);

private:
    struct Entry {
        std::string path;
        u32 references = 0;
        gpu::TextureHandle texture;
        TextureDemand demand;
        bool loading = false, failed = false, loadedOnce = false;
        u32 requestedSize = 0;
    };
    struct Arrival {
        StreamedTextureId id;
        Result<TextureData> result;
    };
    struct Inbox { // shared with jobs, which may outlive the streamer
        std::mutex mutex;
        std::vector<Arrival> arrivals;
    };
    void load(StreamedTextureId id, Entry& e, u32 size);
    void accept(Arrival& a);

    gpu::Device& m_device;
    JobSystem* m_jobs;
    Loader m_loader;
    std::string m_root;
    u64 m_budget = u64{2048} << 20;
    std::shared_ptr<Inbox> m_inbox = std::make_shared<Inbox>();
    std::vector<Arrival> m_waiting; // read, but over this frame's upload limit
    HandlePool<Entry, StreamedTextureTag> m_entries;
    std::unordered_map<std::string, StreamedTextureId> m_byPath;
    std::vector<StreamedTextureId> m_changed;
    u32 m_loading = 0;
    u64 m_loads = 0;
};

} // namespace exo::render
