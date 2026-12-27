#include "render/texture_streamer.h"

#include "assets/ktx2.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <numeric>
#include <queue>

namespace exo::render {
namespace {
constexpr u32 kMaxLoads = 4;                    // at once; each holds a file in memory
constexpr u64 kUploadBytesPerFrame = 24u << 20; // one 4096x4096 BC7 texture; at least one upload always proceeds
} // namespace

// ---------------------------------------------------------------- policy

u64 textureBytes(u32 size, f64 bytesPerTexel) {
    return static_cast<u64>(f64{4.0 / 3.0} * size * size * bytesPerTexel); // the levels sum to 4/3 of the first
}

std::vector<u32> planTextures(std::span<const TextureDemand> demands, u64 budget) {
    std::vector<u32> sizes(demands.size());
    u64 used = 0;
    for (size_t i = 0; i < demands.size(); ++i) {
        sizes[i] = std::min(demands[i].full, kSmallestTexture);
        used += textureBytes(sizes[i], demands[i].bytesPerTexel);
    }
    struct Step {
        f64 value;
        size_t index;
        bool operator<(const Step& o) const { return value != o.value ? value < o.value : index > o.index; }
    };
    std::priority_queue<Step> steps;
    const auto offer = [&](size_t i) {
        const TextureDemand& d = demands[i];
        if (sizes[i] < std::min(d.wanted, d.full))
            steps.push({f64{d.priority} * d.wanted / sizes[i], i}); // how far each texel is stretched
    };
    for (size_t i = 0; i < demands.size(); ++i) offer(i);
    const auto grow = [&](size_t i, u32 size) {
        const f64 bpt = demands[i].bytesPerTexel;
        const u64 extra = textureBytes(size, bpt) - textureBytes(sizes[i], bpt);
        if (used + extra > budget) return false;
        used += extra;
        sizes[i] = size;
        return true;
    };
    while (!steps.empty()) {
        const size_t i = steps.top().index;
        steps.pop();
        if (grow(i, std::min(sizes[i] * 2, demands[i].full))) offer(i);
    }
    // Spare room keeps what is already loaded.
    std::vector<size_t> order(demands.size());
    std::iota(order.begin(), order.end(), size_t{0});
    std::stable_sort(order.begin(), order.end(),
                     [&](size_t a, size_t b) { return demands[a].priority > demands[b].priority; });
    for (const size_t i : order)
        if (demands[i].resident > sizes[i]) grow(i, demands[i].resident);
    return sizes;
}

u32 wantedTextureSize(f32 tileMetres, f32 distance, f32 pixelsPerRadian) {
    const f32 pixels = tileMetres * pixelsPerRadian / std::max(distance, 0.1f);
    return std::bit_ceil(static_cast<u32>(std::clamp(pixels, 1.0f, 16384.0f)));
}

// ---------------------------------------------------------------- streamer

TextureStreamer::TextureStreamer(gpu::Device& device, JobSystem* jobs, Loader loader)
    : m_device(device), m_jobs(jobs), m_loader(std::move(loader)) {}

TextureStreamer::~TextureStreamer() {
    m_entries.forEach([&](StreamedTextureId, Entry& e) { m_device.destroy(e.texture); });
}

Result<TextureData> TextureStreamer::loadTextureUpTo(const std::string& path, u32 maxSize) {
    if (path.ends_with(".ktx2")) return loadKtx2(path, maxSize); // reads only the levels it needs
    auto texture = loadTexture(path);
    if (!texture) return texture;
    size_t skip = 0;
    while (skip + 1 < texture->levels.size() &&
           std::max(texture->levels[skip].width, texture->levels[skip].height) > maxSize)
        ++skip;
    texture->levels.erase(texture->levels.begin(), texture->levels.begin() + static_cast<std::ptrdiff_t>(skip));
    return texture;
}

StreamedTextureId TextureStreamer::acquire(const std::string& path) {
    if (const auto it = m_byPath.find(path); it != m_byPath.end()) {
        ++m_entries.get(it->second)->references;
        return it->second;
    }
    Entry e;
    e.path = path;
    e.references = 1;
    const StreamedTextureId id = m_entries.insert(std::move(e));
    m_byPath.emplace(path, id);
    return id;
}

void TextureStreamer::release(StreamedTextureId id) {
    Entry* e = m_entries.get(id);
    if (!e || --e->references > 0) return;
    m_device.destroy(e->texture);
    m_byPath.erase(e->path);
    m_entries.remove(id);
}

void TextureStreamer::want(StreamedTextureId id, u32 size, f32 priority) {
    if (Entry* e = m_entries.get(id)) {
        e->demand.wanted = std::max(e->demand.wanted, size);
        e->demand.priority = std::max(e->demand.priority, priority);
    }
}

void TextureStreamer::load(StreamedTextureId id, Entry& e, u32 size) {
    e.loading = true;
    e.requestedSize = size;
    ++m_loading;
    ++m_loads;
    const bool absolute = !e.path.empty() && (e.path[0] == '/' || e.path.find(':') != std::string::npos);
    const std::string path = m_root.empty() || absolute ? e.path : m_root + "/" + e.path;
    auto work = [inbox = m_inbox, loader = m_loader, id, path, size] {
        Result<TextureData> loaded = loader(path, size);
        if (loaded)
            if (Status valid = loaded->validate(); !valid) loaded = Error{path + ": " + valid.error()};
        std::scoped_lock lock(inbox->mutex);
        inbox->arrivals.push_back({id, std::move(loaded)});
    };
    if (m_jobs)
        m_jobs->submit(JobPriority::Streaming, std::move(work));
    else
        work();
}

void TextureStreamer::accept(Arrival& a) {
    Entry* e = m_entries.get(a.id);
    if (!e) return; // released while loading
    e->loading = false;
    if (!a.result) {
        e->failed = true; // not retried: a missing file would be read again every frame
        LOG_WARN("render", "texture not loaded: {}", a.result.error());
        return;
    }
    const TextureData& data = *a.result;
    const TextureData::Level& top = data.levels[0];
    const u32 size = std::max(top.width, top.height);
    const gpu::TextureHandle texture = m_device.createTexture({.width = top.width,
                                                               .height = top.height,
                                                               .format = data.format,
                                                               .mips = static_cast<u32>(data.levels.size()),
                                                               .name = e->path});
    for (u32 mip = 0; mip < data.levels.size(); ++mip)
        m_device.upload(texture, mip, 0,
                        std::as_bytes(std::span(data.bytes).subspan(data.levels[mip].offset, data.levels[mip].size)));
    m_device.destroy(e->texture);
    e->texture = texture;
    e->demand.resident = size;
    // A loader returns less than asked only when the file has no more.
    if (size < e->requestedSize)
        e->demand.full = size;
    else if (!e->loadedOnce)
        e->demand.full = ~0u; // unknown until a larger size is asked for
    e->demand.bytesPerTexel = static_cast<f64>(top.size) / (f64{1} * top.width * top.height);
    e->loadedOnce = true;
    m_changed.push_back(a.id);
}

const std::vector<StreamedTextureId>& TextureStreamer::update() {
    m_changed.clear();
    std::vector<StreamedTextureId> ids;
    std::vector<TextureDemand> demands;
    m_entries.forEach([&](StreamedTextureId id, Entry& e) {
        if (!e.failed || e.loadedOnce) {
            ids.push_back(id);
            demands.push_back(e.demand);
        }
        e.demand.wanted = 0;
        e.demand.priority = 0.0f;
    });
    const std::vector<u32> sizes = planTextures(demands, m_budget);

    // Smaller first: frees memory before it is used, and gets something on screen for new textures soonest.
    std::vector<size_t> order(ids.size());
    std::iota(order.begin(), order.end(), size_t{0});
    std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) {
        const auto rank = [&](size_t i) { return demands[i].resident == 0 || sizes[i] < demands[i].resident; };
        return rank(a) != rank(b) ? rank(a) : demands[a].priority > demands[b].priority;
    });
    for (const size_t i : order) {
        if (m_loading >= kMaxLoads) break;
        Entry& e = *m_entries.get(ids[i]);
        if (!e.loading && !e.failed && sizes[i] != demands[i].resident) load(ids[i], e, sizes[i]);
    }

    {
        std::scoped_lock lock(m_inbox->mutex);
        for (Arrival& a : m_inbox->arrivals) m_waiting.push_back(std::move(a));
        m_inbox->arrivals.clear();
    }
    u64 bytes = 0;
    size_t done = 0;
    for (; done < m_waiting.size() && bytes < kUploadBytesPerFrame; ++done) {
        if (m_waiting[done].result) bytes += m_waiting[done].result->bytes.size();
        accept(m_waiting[done]);
        --m_loading;
    }
    m_waiting.erase(m_waiting.begin(), m_waiting.begin() + static_cast<std::ptrdiff_t>(done));
    return m_changed;
}

u32 TextureStreamer::sampledIndex(StreamedTextureId id) const {
    const Entry* e = m_entries.get(id);
    return e && e->texture ? m_device.get(e->texture).sampledIndex : gpu::kNoTexture;
}
u32 TextureStreamer::residentSize(StreamedTextureId id) const {
    const Entry* e = m_entries.get(id);
    return e ? e->demand.resident : 0;
}
bool TextureStreamer::failed(StreamedTextureId id) const {
    const Entry* e = m_entries.get(id);
    return e && e->failed;
}

TextureStreamerStats TextureStreamer::stats() {
    TextureStreamerStats s;
    m_entries.forEach([&](StreamedTextureId, const Entry& e) {
        ++s.textures;
        s.failed += e.failed;
        if (e.texture) s.residentBytes += m_device.get(e.texture).bytes;
    });
    s.loading = m_loading;
    s.budget = m_budget;
    s.loads = m_loads;
    return s;
}

} // namespace exo::render
