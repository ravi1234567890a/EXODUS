#pragma once
// Sectioned key=value text. Used for settings files and material definitions.
//   [section]
//   key = value   # comment
#include "core/result.h"
#include "core/types.h"

#include <map>
#include <string>
#include <string_view>

namespace exo {

class Config {
public:
    static Result<Config> parse(std::string_view text);
    static Result<Config> load(const std::string& path);
    [[nodiscard]] Status save(const std::string& path) const;
    [[nodiscard]] std::string toString() const;

    // Keys are "section.key", or "key" for entries before the first section.
    [[nodiscard]] bool has(const std::string& key) const { return m_values.contains(key); }
    [[nodiscard]] std::string getString(const std::string& key, std::string fallback = {}) const;
    [[nodiscard]] i64 getInt(const std::string& key, i64 fallback) const;
    [[nodiscard]] f64 getFloat(const std::string& key, f64 fallback) const;
    [[nodiscard]] bool getBool(const std::string& key, bool fallback) const;
    [[nodiscard]] vec3 getVec3(const std::string& key, vec3 fallback) const; // "r g b"
    void set(const std::string& key, std::string value) { m_values[key] = std::move(value); }

    [[nodiscard]] const std::map<std::string, std::string>& values() const { return m_values; }

private:
    std::map<std::string, std::string> m_values;
};

} // namespace exo
