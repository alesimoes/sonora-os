// SPDX-License-Identifier: GPL-3.0-or-later
//
// The seam between the neutral assistant code and the OS (ADR-0332 §2,
// ADR-0008 §1): starting a child, feeding its stdin, reading its output with
// a cap, and stopping it. The POSIX implementation lives in an edge module
// (slice L2); this header names no platform type.
#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace sonora::assistant {

struct ProcessSpec {
    // argv[0] is looked up on PATH; no shell ever sees these strings.
    std::vector<std::string> argv;
    // The child's whole environment, "NAME=value" each; nothing else inherited.
    std::vector<std::string> env;
    std::string stdin_body;
    // Run in a fresh, empty temporary directory, removed after the child is
    // reaped, so no project file is in the child's reach.
    bool fresh_temp_cwd = true;
    std::size_t max_output_bytes = 0;
    std::uint32_t time_limit_ms = 0;
};

enum class ProcessEnd {
    Exited,     // ran and exited; see exit_code
    NotFound,   // argv[0] is not on PATH
    StartFailed,
    TimedOut,   // stopped after time_limit_ms
    Cancelled,  // stopped because `cancel` became true
};

struct ProcessOutcome {
    ProcessEnd end = ProcessEnd::StartFailed;
    int exit_code = -1;
    std::string out;
    std::string err;
    bool truncated = false;  // stdout or stderr hit max_output_bytes
};

class ProcessLauncher {
public:
    virtual ~ProcessLauncher() = default;
    // Blocks the calling (worker) thread until the child is reaped. A child
    // past its limit or cancelled is stopped as ADR-0332 §2 says (close
    // stdin, SIGINT, SIGTERM, SIGKILL) and always reaped before returning.
    virtual ProcessOutcome run(const ProcessSpec& spec, const std::atomic<bool>& cancel) = 0;
};

}  // namespace sonora::assistant
