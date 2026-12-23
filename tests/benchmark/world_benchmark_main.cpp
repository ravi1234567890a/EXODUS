#include "world_benchmark.h"

#include <cstdio>

int main() { std::fputs(exo::bench::measureWorld().c_str(), stdout); }
