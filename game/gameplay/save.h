#pragma once
// Save files: a header line with the format version and a checksum, then readable text.
// The last good file is kept beside the save, and a file from a newer version is never overwritten.
#include "core/result.h"
#include "gameplay/state.h"

#include <string>
#include <string_view>

namespace exo::gameplay {

inline constexpr u32 kSaveVersion = 2; // 2 added world.body: an older game would put a moon save on the home planet

[[nodiscard]] std::string writeSave(const GameState& state);
// Rejects a damaged or newer file. Values that make no sense (negative counts, NaN) are corrected.
[[nodiscard]] Result<GameState> readSave(std::string_view text);

// Writes `path`, first copying the good save already there to `path`.bak.
[[nodiscard]] Status saveGame(const std::string& path, const GameState& state);

struct LoadedGame {
    GameState state;
    bool fromBackup = false; // the save was unreadable; it is kept as `path`.damaged
};
[[nodiscard]] Result<LoadedGame> loadGame(const std::string& path);

} // namespace exo::gameplay
