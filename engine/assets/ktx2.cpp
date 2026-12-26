#include "assets/ktx2.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cstring>
#include <format>
#include <fstream>

namespace exo {
namespace {

constexpr std::array<u8, 12> kIdentifier = {0xAB, 'K', 'T', 'X', ' ', '2', '0', 0xBB, '\r', '\n', 0x1A, '\n'};
constexpr size_t kHeaderBytes = 80, kIndexEntryBytes = 24;
constexpr u32 kMaxSize = 16384; // also keeps every size below far from overflow
constexpr size_t kMaxHeadBytes = kHeaderBytes + 15 * kIndexEntryBytes; // 15 levels: 16384 down to 1

static_assert(std::endian::native == std::endian::little, "KTX2 files are little endian");

template <typename T> T readAt(std::span<const u8> bytes, size_t offset) {
    T value;
    std::memcpy(&value, bytes.data() + offset, sizeof(T));
    return value;
}

Format fromVkFormat(u32 vk) {
    switch (vk) {
    case 9: return Format::R8Unorm;
    case 16: return Format::RG8Unorm;
    case 37: return Format::RGBA8Unorm;
    case 43: return Format::RGBA8Srgb;
    case 133: return Format::BC1Unorm;
    case 134: return Format::BC1Srgb;
    case 137: return Format::BC3Unorm;
    case 138: return Format::BC3Srgb;
    case 139: return Format::BC4Unorm;
    case 141: return Format::BC5Unorm;
    case 143: return Format::BC6HFloat;
    case 145: return Format::BC7Unorm;
    case 146: return Format::BC7Srgb;
    default: return Format::Undefined;
    }
}

struct Layout {
    Format format = Format::Undefined;
    std::vector<TextureData::Level> levels; // offsets are from the start of the file
};

// `head` is the start of the file: the header and as much of the level index as exists.
Result<Layout> parseLayout(std::span<const u8> head, u64 fileBytes) {
    if (head.size() < kHeaderBytes || !std::equal(kIdentifier.begin(), kIdentifier.end(), head.begin()))
        return Error{"not a KTX2 file"};
    const u32 vkFormat = readAt<u32>(head, 12), width = readAt<u32>(head, 20), height = readAt<u32>(head, 24);
    const u32 depth = readAt<u32>(head, 28), layers = readAt<u32>(head, 32), faces = readAt<u32>(head, 36);
    const u32 levelCount = readAt<u32>(head, 40), supercompression = readAt<u32>(head, 44);

    Layout layout;
    layout.format = fromVkFormat(vkFormat);
    if (layout.format == Format::Undefined) return Error{std::format("unsupported VkFormat {}", vkFormat)};
    if (supercompression != 0) return Error{std::format("unsupported supercompression {}", supercompression)};
    if (depth != 0 || layers != 0 || faces != 1) return Error{"only plain 2D textures are supported"};
    if (width == 0 || height == 0 || width > kMaxSize || height > kMaxSize)
        return Error{std::format("unsupported size {}x{}", width, height)};
    if (levelCount != static_cast<u32>(std::bit_width(std::max(width, height))))
        return Error{std::format("{} levels is not a full mip chain for {}x{}", levelCount, width, height)};
    if (head.size() < kHeaderBytes + levelCount * kIndexEntryBytes) return Error{"truncated level index"};

    for (u32 i = 0; i < levelCount; ++i) {
        const size_t entry = kHeaderBytes + i * kIndexEntryBytes;
        const u64 offset = readAt<u64>(head, entry), size = readAt<u64>(head, entry + 8);
        const TextureData::Level level{static_cast<size_t>(offset), static_cast<size_t>(size), std::max(1u, width >> i),
                                       std::max(1u, height >> i)};
        if (size != levelBytes(layout.format, level.width, level.height))
            return Error{std::format("level {} has the wrong size", i)};
        if (offset > fileBytes || size > fileBytes - offset) return Error{std::format("level {} is truncated", i)};
        layout.levels.push_back(level);
    }
    return layout;
}

// Lays the levels from `first` on out for TextureData. `read` copies file bytes: (file offset, destination).
template <typename Read> Result<TextureData> gather(const Layout& layout, size_t first, Read&& read) {
    TextureData texture;
    texture.format = layout.format;
    size_t total = 0;
    for (size_t i = first; i < layout.levels.size(); ++i) {
        TextureData::Level level = layout.levels[i];
        level.offset = total;
        total += level.size; // a multiple of the block size, so every level stays aligned for the GPU copy
        texture.levels.push_back(level);
    }
    texture.bytes.resize(total);
    for (size_t i = layout.levels.size(); i-- > first;) { // file order: smallest first
        const TextureData::Level& to = texture.levels[i - first];
        if (!read(layout.levels[i].offset, std::span(texture.bytes).subspan(to.offset, to.size)))
            return Error{std::format("cannot read level {}", i)};
    }
    return texture;
}

} // namespace

Result<TextureData> parseKtx2(std::span<const u8> file) {
    auto layout = parseLayout(file, file.size());
    if (!layout) return Error{layout.error()};
    return gather(*layout, 0, [&](size_t offset, std::span<u8> to) {
        std::memcpy(to.data(), file.data() + offset, to.size());
        return true;
    });
}

Result<TextureData> loadKtx2(const std::string& path, u32 maxSize) {
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    if (!in) return Error{"cannot open " + path};
    const std::streamoff fileBytes = in.tellg();
    if (fileBytes < 0) return Error{"cannot read " + path};
    std::vector<u8> head(std::min(static_cast<size_t>(fileBytes), kMaxHeadBytes));
    const auto readAtOffset = [&](size_t offset, std::span<u8> to) {
        in.seekg(static_cast<std::streamoff>(offset));
        in.read(reinterpret_cast<char*>(to.data()), static_cast<std::streamsize>(to.size()));
        return static_cast<bool>(in);
    };
    if (!readAtOffset(0, head)) return Error{"cannot read " + path};
    auto layout = parseLayout(head, static_cast<u64>(fileBytes));
    if (!layout) return Error{path + ": " + layout.error()};

    size_t first = 0;
    const auto& levels = layout->levels;
    while (first + 1 < levels.size() && std::max(levels[first].width, levels[first].height) > maxSize) ++first;
    auto texture = gather(*layout, first, readAtOffset);
    if (!texture) return Error{path + ": " + texture.error()};
    return texture;
}

void registerKtx2Loader() { registerTextureLoader(".ktx2", parseKtx2); }

} // namespace exo
