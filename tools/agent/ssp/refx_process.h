// SPDX-License-Identifier: GPL-3.0-or-later
//
// The real RefxAnalyzer: runs `sonora-analyze reference-fx <wav> --out F`
// as a child in a process group of its own, reads the report back and
// deletes what it wrote. Privacy (ADR-0339): the child's stdout and stderr
// go to a file in a private (0700) work directory, never to this server's
// streams (stdout is the MCP channel, stderr the log) and never to the
// model, because the analyser names the file in its errors. What a refusal
// says names no path.
#pragma once

#include <cstdint>
#include <string>
#include <utility>

#include "refx_provider.h"

namespace sonora::agent::ssp {

class ProcessRefxAnalyzer final : public RefxAnalyzer {
public:
    // `program`: the sonora-analyze executable's path. `work_dir`: where the
    // report and the log are written for the length of one call; created
    // 0700. `poll_ms`: how long one wait on the child lasts before the
    // call's cancel flag is read again.
    ProcessRefxAnalyzer(std::string program, std::string work_dir, int poll_ms = 200)
        : program_(std::move(program)), work_dir_(std::move(work_dir)), poll_ms_(poll_ms) {}

    bool analyze(const RefxRequest& request, const CallContext& ctx, json::Value& report,
                 std::string& why) override;

private:
    std::string program_;
    std::string work_dir_;
    int poll_ms_;
    std::uint64_t runs_ = 0;
};

// The analyser next to this executable, else empty.
std::string default_refx_program();
// $XDG_CACHE_HOME/sonora/refx, else ~/.cache/sonora/refx; empty when
// neither is known.
std::string default_refx_work_dir();

}  // namespace sonora::agent::ssp
