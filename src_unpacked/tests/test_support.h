#pragma once
// Shared test harness helpers.
//
// Tests must not use raw std::system() for child processes and must not hard-code
// developer drives. Fixture commands go through msf::captureSilent (hidden
// window, bounded timeout); scratch directories live under D:/Temp/OpenCodeWork
// when available (CI/other machines fall back to the system temp directory) and
// only test-owned msf_* paths may be removed.
#include "../src/proc_capture.h"

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <system_error>

inline std::filesystem::path testWorkRoot() {
#ifdef _WIN32
    std::error_code ec;
    // Native backslash path so path.string() matches temp_directory_path()
    // semantics that product string-path contracts already expect on Windows.
    const std::filesystem::path preferred("D:\\Temp\\OpenCodeWork");
    if (std::filesystem::is_directory(preferred, ec)) return preferred;
#endif
    return std::filesystem::temp_directory_path();
}

inline std::filesystem::path testWorkPath(const std::string& name) {
    return testWorkRoot() / name;
}

inline bool isTestOwnedPath(const std::filesystem::path& path) {
    std::error_code ec;
    const auto root = std::filesystem::weakly_canonical(testWorkRoot(), ec);
    if (ec) return false;
    const auto absolute = std::filesystem::absolute(path, ec);
    if (ec) return false;
    const auto candidate = std::filesystem::weakly_canonical(absolute, ec);
    if (ec) return false;
    const auto relative = candidate.lexically_relative(root);
    if (relative.empty() || relative == ".") return false;
    const auto first = relative.begin();
    if (first == relative.end()) return false;
    if (first->string().rfind("..", 0) == 0) return false;
    return first->string().rfind("msf_", 0) == 0;
}

inline void removeTestPath(const std::filesystem::path& path, std::error_code& ec) {
    ec.clear();
    if (!isTestOwnedPath(path)) {
        std::fprintf(stderr, "test_support: refusing to remove non-test path: %s\n",
                     path.string().c_str());
        std::abort();
    }
    std::filesystem::remove_all(path, ec);
}

inline void removeTestPath(const std::filesystem::path& path) {
    std::error_code ec;
    removeTestPath(path, ec);
}

inline int runTestCommand(const std::string& rawCommand, unsigned timeoutMs = 120000) {
    std::string command = rawCommand;
    const std::string infoLevel = "-loglevel info";
    for (const char* quiet : {"-loglevel error", "-loglevel quiet"}) {
        const std::string token(quiet);
        std::size_t pos = 0;
        while ((pos = command.find(token, pos)) != std::string::npos) {
            command.replace(pos, token.size(), infoLevel);
            pos += infoLevel.size();
        }
    }
    std::string output;
    return msf::captureSilent(command, output, timeoutMs) ? 0 : 1;
}
