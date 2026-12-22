#include "core/file.h"

#include <cstdlib>
#include <filesystem>
#include <fstream>

#ifdef _WIN32
#include <windows.h>
#endif

namespace fs = std::filesystem;

namespace exo {

Result<std::vector<u8>> readFile(const std::string& path) {
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    if (!in) return Error{"cannot open " + path};
    const std::streamoff size = in.tellg();
    if (size < 0) return Error{"cannot read " + path};
    std::vector<u8> bytes(static_cast<size_t>(size));
    in.seekg(0);
    if (size > 0 && !in.read(reinterpret_cast<char*>(bytes.data()), size)) return Error{"short read: " + path};
    return bytes;
}

Result<std::string> readTextFile(const std::string& path) {
    auto bytes = readFile(path);
    if (!bytes) return Error{bytes.error()};
    return std::string(bytes->begin(), bytes->end());
}

Status writeFileAtomic(const std::string& path, std::span<const u8> bytes) {
    std::error_code ec;
    if (const fs::path parent = fs::path(path).parent_path(); !parent.empty()) fs::create_directories(parent, ec);
    const std::string temp = path + ".tmp";
    {
        std::ofstream out(temp, std::ios::binary | std::ios::trunc);
        if (!out) return Error{"cannot create " + temp};
        out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
        out.flush();
        if (!out) return Error{"cannot write " + temp};
    }
    fs::rename(temp, path, ec); // replaces an existing file on both Windows and POSIX
    if (ec) return Error{"cannot replace " + path + ": " + ec.message()};
    return Ok{};
}

Status writeFileAtomic(const std::string& path, std::string_view text) {
    return writeFileAtomic(path, std::span(reinterpret_cast<const u8*>(text.data()), text.size()));
}

std::string executableDirectory() {
#ifdef _WIN32
    wchar_t buffer[32768];
    const DWORD length = GetModuleFileNameW(nullptr, buffer, static_cast<DWORD>(std::size(buffer)));
    return fs::path(std::wstring(buffer, length)).parent_path().string();
#else
    std::error_code ec;
    const fs::path exe = fs::read_symlink("/proc/self/exe", ec);
    return ec ? std::string(".") : exe.parent_path().string();
#endif
}

std::string userDataDirectory() {
#ifdef _WIN32
    const char* base = std::getenv("LOCALAPPDATA");
#else
    const char* base = std::getenv("XDG_DATA_HOME");
    if (!base) {
        if (const char* home = std::getenv("HOME")) return (fs::path(home) / ".local/share/Exodus").string();
    }
#endif
    return base ? (fs::path(base) / "Exodus").string() : executableDirectory();
}

} // namespace exo
