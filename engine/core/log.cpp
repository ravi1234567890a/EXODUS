#include "core/log.h"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <mutex>

namespace exo::log {
namespace {

std::mutex g_mutex;
std::FILE* g_file = nullptr;
std::atomic<Level> g_level{Level::Info};

double secondsSinceStart() {
    static const auto start = std::chrono::steady_clock::now();
    return std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
}

constexpr const char* kNames[] = {"TRACE", "DEBUG", "INFO ", "WARN ", "ERROR", "FATAL"};

} // namespace

void init(const std::string& filePath) {
    std::scoped_lock lock(g_mutex);
    secondsSinceStart();
    if (g_file) std::fclose(g_file);
    g_file = nullptr;
    if (filePath.empty()) return;
    std::error_code ec;
    std::filesystem::create_directories(std::filesystem::path(filePath).parent_path(), ec);
    g_file = std::fopen(filePath.c_str(), "w");
    if (!g_file) std::fprintf(stderr, "log: cannot open %s, logging to the console only\n", filePath.c_str());
}

void shutdown() {
    std::scoped_lock lock(g_mutex);
    if (g_file) std::fclose(g_file);
    g_file = nullptr;
}

void setLevel(Level minimum) { g_level = minimum; }
Level level() { return g_level; }

void write(Level lvl, std::string_view channel, std::string_view message) {
    const std::string line =
        std::format("[{:9.3f}] {} {:<8} {}\n", secondsSinceStart(), kNames[static_cast<int>(lvl)], channel, message);
    std::scoped_lock lock(g_mutex);
    std::fwrite(line.data(), 1, line.size(), stderr);
    if (g_file) {
        std::fwrite(line.data(), 1, line.size(), g_file);
        if (lvl >= Level::Warn) std::fflush(g_file); // keep evidence if we crash next
    }
}

void flush() {
    std::scoped_lock lock(g_mutex);
    if (g_file) std::fflush(g_file);
}

} // namespace exo::log
