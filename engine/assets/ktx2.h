#pragma once
// Reads the KTX 2.0 textures that tools/assets/build_textures.py writes: one 2D image with a full mip chain
// and no supercompression. Anything else is an error, not a guess.
#include "assets/texture_data.h"

namespace exo {

// The whole file, already in memory.
Result<TextureData> parseKtx2(std::span<const u8> file);

// Reads only the levels whose width and height are at most maxSize, down to 1x1. levels[0] is the largest of
// them. Mips are stored smallest first, so the rest of the file is never read. Safe to call from any thread.
Result<TextureData> loadKtx2(const std::string& path, u32 maxSize = ~0u);

// Makes loadTexture() accept ".ktx2". Call once at start-up.
void registerKtx2Loader();

} // namespace exo
