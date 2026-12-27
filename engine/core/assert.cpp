#include "core/assert.h"

#include <csignal>
#include <cstdlib>
#include <exception>
#include <filesystem>

#ifdef _WIN32
#include <windows.h>
// windows.h must come first.
#include <dbghelp.h>
#endif

namespace exo {
namespace {

std::string g_dumpDir;

#ifdef _WIN32
LONG WINAPI onUnhandledException(EXCEPTION_POINTERS* info) {
    const std::string path = (std::filesystem::path(g_dumpDir) / "crash.dmp").string();
    HANDLE file = CreateFileA(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file != INVALID_HANDLE_VALUE) {
        MINIDUMP_EXCEPTION_INFORMATION mei{GetCurrentThreadId(), info, FALSE};
        MiniDumpWriteDump(GetCurrentProcess(), GetCurrentProcessId(), file, MiniDumpNormal, &mei, nullptr, nullptr);
        CloseHandle(file);
    }
    log::write(log::Level::Fatal, "crash",
               std::format("exception 0x{:08x}, minidump: {}",
                           static_cast<unsigned>(info->ExceptionRecord->ExceptionCode), path));
    log::flush();
    return EXCEPTION_EXECUTE_HANDLER;
}
#else
void onSignal(int sig) {
    // Not strictly async-signal-safe, but the process is already lost and the log line is worth the risk.
    log::write(log::Level::Fatal, "crash", std::format("signal {}", sig));
    log::flush();
    std::signal(sig, SIG_DFL);
    std::raise(sig);
}
#endif

} // namespace

void fail(const char* expression, const char* file, int line, const std::string& message) {
    log::write(log::Level::Fatal, "assert", std::format("{}:{}: {} {}", file, line, expression, message));
    log::flush();
    std::abort();
}

void installCrashHandler(const std::string& dumpDirectory) {
    g_dumpDir = dumpDirectory;
    std::error_code ec;
    std::filesystem::create_directories(dumpDirectory, ec);
#ifdef _WIN32
    SetUnhandledExceptionFilter(onUnhandledException);
#else
    for (int sig : {SIGSEGV, SIGFPE, SIGILL, SIGBUS}) std::signal(sig, onSignal);
#endif
    std::set_terminate([] {
        std::string what = "unknown";
        if (auto e = std::current_exception()) {
            try {
                std::rethrow_exception(e);
            } catch (const std::exception& ex) {
                what = ex.what();
            } catch (...) {
            }
        }
        log::write(log::Level::Fatal, "crash", "terminate: " + what);
        log::flush();
        std::abort();
    });
}

} // namespace exo
