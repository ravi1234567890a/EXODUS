#pragma once
#include "core/result.h"
#include "core/types.h"

#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace exo {

Result<std::vector<u8>> readFile(const std::string& path);
Result<std::string> readTextFile(const std::string& path);

// Writes to a temporary file and renames it, so a crash never leaves a half-written file.
Status writeFileAtomic(const std::string& path, std::span<const u8> bytes);
Status writeFileAtomic(const std::string& path, std::string_view text);

std::string executableDirectory(); // shaders and assets are found relative to this
std::string userDataDirectory();   // saves, settings, logs (%LOCALAPPDATA%\Exodus on Windows)

} // namespace exo
