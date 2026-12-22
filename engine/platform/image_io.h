#pragma once
#include "core/result.h"
#include "core/types.h"

#include <span>
#include <string>

namespace exo {
Status savePng(const std::string& path, uvec2 size, std::span<const u8> rgba8);
}
