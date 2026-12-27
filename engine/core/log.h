#pragma once
// Thread-safe logging to stderr and a log file. Use: LOG_INFO("gpu", "picked {}", name);
#include <format>
#include <string>
#include <string_view>

namespace exo::log {

enum class Level { Trace, Debug, Info, Warn, Error, Fatal };

void init(const std::string& filePath); // empty path: console only
void shutdown();
void setLevel(Level minimum);
[[nodiscard]] Level level();
void write(Level level, std::string_view channel, std::string_view message);
void flush();

template <typename... Args>
void print(Level lvl, std::string_view channel, std::format_string<Args...> fmt, Args&&... args) {
    if (lvl >= level()) write(lvl, channel, std::format(fmt, std::forward<Args>(args)...));
}

} // namespace exo::log

#define LOG_TRACE(channel, ...) ::exo::log::print(::exo::log::Level::Trace, channel, __VA_ARGS__)
#define LOG_DEBUG(channel, ...) ::exo::log::print(::exo::log::Level::Debug, channel, __VA_ARGS__)
#define LOG_INFO(channel, ...) ::exo::log::print(::exo::log::Level::Info, channel, __VA_ARGS__)
#define LOG_WARN(channel, ...) ::exo::log::print(::exo::log::Level::Warn, channel, __VA_ARGS__)
#define LOG_ERROR(channel, ...) ::exo::log::print(::exo::log::Level::Error, channel, __VA_ARGS__)
