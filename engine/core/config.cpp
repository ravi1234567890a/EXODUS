#include "core/config.h"

#include "core/file.h"

#include <locale>
#include <optional>
#include <sstream>

namespace exo {
namespace {

std::string_view trim(std::string_view s) {
    const auto first = s.find_first_not_of(" \t\r");
    if (first == std::string_view::npos) return {};
    return s.substr(first, s.find_last_not_of(" \t\r") - first + 1);
}

// Independent of the user's locale: "0.5" must parse on a machine that writes "0,5".
template <typename T> std::optional<T> parseNumber(const std::string& text) {
    std::istringstream in(text);
    in.imbue(std::locale::classic());
    T v{};
    if (!(in >> v)) return std::nullopt;
    in >> std::ws;
    return in.eof() ? std::optional<T>(v) : std::nullopt;
}

template <typename T> T numberOr(const Config& c, const std::string& key, T fallback) {
    if (!c.has(key)) return fallback;
    if (auto v = parseNumber<T>(c.getString(key))) return *v;
    LOG_WARN("config", "'{}' is not a number: '{}'", key, c.getString(key));
    return fallback;
}

} // namespace

Result<Config> Config::parse(std::string_view text) {
    Config out;
    std::string section;
    int lineNumber = 0;
    while (!text.empty()) {
        ++lineNumber;
        const auto eol = text.find('\n');
        std::string_view line = text.substr(0, eol);
        text = eol == std::string_view::npos ? std::string_view{} : text.substr(eol + 1);
        line = trim(line.substr(0, line.find('#')));
        if (line.empty()) continue;
        if (line.front() == '[') {
            if (line.back() != ']') return Error{std::format("line {}: missing ']'", lineNumber)};
            section = std::string(trim(line.substr(1, line.size() - 2)));
            continue;
        }
        const auto eq = line.find('=');
        if (eq == std::string_view::npos) return Error{std::format("line {}: expected key = value", lineNumber)};
        const std::string key(trim(line.substr(0, eq)));
        if (key.empty()) return Error{std::format("line {}: empty key", lineNumber)};
        out.m_values[section.empty() ? key : section + "." + key] = std::string(trim(line.substr(eq + 1)));
    }
    return out;
}

Result<Config> Config::load(const std::string& path) {
    auto text = readTextFile(path);
    if (!text) return Error{text.error()};
    auto parsed = parse(*text);
    if (!parsed) return Error{path + ": " + parsed.error()};
    return parsed;
}

std::string Config::toString() const {
    std::string top;
    std::map<std::string, std::string> sections;
    for (const auto& [key, value] : m_values) {
        const auto dot = key.find('.');
        if (dot == std::string::npos) {
            top += key + " = " + value + "\n";
        } else {
            sections[key.substr(0, dot)] += key.substr(dot + 1) + " = " + value + "\n";
        }
    }
    for (const auto& [name, body] : sections) top += "\n[" + name + "]\n" + body;
    return top;
}

Status Config::save(const std::string& path) const { return writeFileAtomic(path, toString()); }

std::string Config::getString(const std::string& key, std::string fallback) const {
    const auto it = m_values.find(key);
    return it == m_values.end() ? std::move(fallback) : it->second;
}

i64 Config::getInt(const std::string& key, i64 fallback) const { return numberOr(*this, key, fallback); }
f64 Config::getFloat(const std::string& key, f64 fallback) const { return numberOr(*this, key, fallback); }

bool Config::getBool(const std::string& key, bool fallback) const {
    const std::string v = getString(key);
    if (v == "true" || v == "1" || v == "on") return true;
    if (v == "false" || v == "0" || v == "off") return false;
    if (!v.empty()) LOG_WARN("config", "'{}' is not a boolean: '{}'", key, v);
    return fallback;
}

vec3 Config::getVec3(const std::string& key, vec3 fallback) const {
    if (!has(key)) return fallback;
    std::istringstream in(getString(key));
    in.imbue(std::locale::classic());
    vec3 v{};
    if (in >> v.x >> v.y >> v.z) return v;
    LOG_WARN("config", "'{}' is not three numbers: '{}'", key, getString(key));
    return fallback;
}

} // namespace exo
