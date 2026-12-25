#pragma once
// Shared test harness helper.
//
// Test fixtures historically invoked ffmpeg through std::system(). Route that
// through msf::captureSilent (CREATE_NO_WINDOW, bounded timeout) so tests follow
// the same external-process rule as product code. ffmpeg commands in tests use
// -loglevel error, which can produce empty output on success; promote it to
// info because captureSilent treats empty output as failure.
#include "../src/proc_capture.h"

#include <string>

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
