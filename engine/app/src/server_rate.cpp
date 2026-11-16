// SPDX-License-Identifier: GPL-3.0-or-later
//
// The process half of the rate switch (ADR-0270): pw-metadata for
// PipeWire's clock.force-rate, and the execv that starts the engine again.
// POSIX, like the rest of engine/app's entry point.
#include <unistd.h>

#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "sonora/platform/process.h"
#include "sonora/rate_switch.h"

namespace sonora {

namespace {

std::string find_on_path(const char* path, const char* name) {
    if (path == nullptr) return {};
    std::string dirs = path;
    std::size_t start = 0;
    while (start <= dirs.size()) {
        const std::size_t end = dirs.find(':', start);
        const std::string dir = dirs.substr(start, end == std::string::npos ? std::string::npos : end - start);
        if (!dir.empty()) {
            const std::string candidate = dir + "/" + name;
            if (::access(candidate.c_str(), X_OK) == 0) return candidate;
        }
        if (end == std::string::npos) break;
        start = end + 1;
    }
    return {};
}

}  // namespace

PipeWireServerRate::PipeWireServerRate(const char* path)
    : program_(find_on_path(path, "pw-metadata")) {}

bool PipeWireServerRate::force(uint32_t rate, std::string& why) {
    return set("clock.force-rate", std::to_string(rate), why);
}

bool PipeWireServerRate::allow_session_rates(bool on, std::string& why) {
    // Empty gives the server its configured list back.
    return set("clock.allowed-rates", on ? "[ 44100 48000 88200 96000 ]" : "", why);
}

bool PipeWireServerRate::set(const char* key, const std::string& value, std::string& why) {
    if (program_.empty()) {
        why = "pw-metadata is not installed, so this is not a PipeWire server Sonora can move; "
              "start the audio server at the session's rate";
        return false;
    }
    const std::vector<std::string> argv = {program_, "-n", "settings", "0", key, value};
    platform::ChildProcess::Options options;
    options.stdout_path = "/dev/null";
    std::unique_ptr<platform::ChildProcess> child = platform::ChildProcess::spawn(argv, options, why);
    if (!child) return false;
    if (!child->wait(5000)) {
        child->kill();
        child->wait(-1);
        why = "pw-metadata did not answer within 5 s";
        return false;
    }
    if (!child->exited_normally() || child->exit_code() != 0) {
        why = "pw-metadata failed (exit " + std::to_string(child->exit_code()) + ")";
        return false;
    }
    return true;
}

bool restart_engine(const std::vector<std::string>& args, uint32_t rate, bool forced,
                    std::string& why) {
    const std::vector<std::string> next = restart_arguments(args, rate);
    std::vector<char*> argv;
    for (const std::string& a : next) argv.push_back(const_cast<char*>(a.c_str()));
    argv.push_back(nullptr);
    if (forced) {
        ::setenv("SONORA_FORCED_RATE", std::to_string(rate).c_str(), 1);
    } else {
        ::unsetenv("SONORA_FORCED_RATE");
    }
    // The running binary, whatever argv[0] says (a relative path, a wrapper).
    ::execv("/proc/self/exe", argv.data());
    why = std::string("execv: ") + std::strerror(errno);
    return false;
}

}  // namespace sonora
