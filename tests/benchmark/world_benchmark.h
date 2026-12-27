#pragma once
#include <string>

namespace exo::bench {

// CPU cost of the planet: noise, surface samples, patch meshes, and how much terrain each viewpoint asks for.
// Takes a few seconds. Times belong to the machine it runs on; counts are the same everywhere.
std::string measureWorld();

} // namespace exo::bench
