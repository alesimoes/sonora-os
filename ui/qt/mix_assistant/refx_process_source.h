// SPDX-License-Identifier: GPL-3.0-or-later
//
// The production RefxSource (refx_source.h): `sonora-analyze reference-fx
// <path> --out <report>` as a child process in its own group, polled from the
// interface thread, and mix.refx.register (ADR-0349) sent to the engine with
// the tag and the seven numbers of the report's reverb step. The path, the
// audio and the report never cross the wire.
#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <string>

#include "refx_source.h"
#include "sonora/api/refx_style.h"

namespace sonora::platform {
class ChildProcess;
}

namespace sonora::ui {

// From a sonora.refx/1 report to the registration (the rule of
// tools/agent/ssp/refx_style.cpp, ADR-0349 section 5): the vocal's reverb
// step, else the drums', else the first reverb; the tag is "r" and the first
// 12 hex digits of the reference's sha256. Nothing is filled in or clamped.
bool refx_registration_from_report(const std::string& report_json,
                                   api::RefStyleRegistration& out, std::string& why);

// The analyzer: `given`, else env SONORA_ANALYZE_EXE or SONORA_ANALYZE, else
// sonora-analyze beside the running binary. Empty when none is a file.
std::string find_refx_analyzer(const std::string& given = {});

class ProcessRefxSource final : public RefxSource {
public:
    // Sends one command to the engine; 0 when it could not be sent.
    using Send = std::function<std::uint64_t(const std::string& command, const std::string& arg)>;

    ProcessRefxSource(std::string exe, Send send);
    ~ProcessRefxSource() override;

    bool available(std::string& why) const override;
    bool start(const std::string& path, std::string& error) override;
    bool poll(RefxProgress& progress, RefxOutcome& out) override;
    void cancel() override;
    void set_online(bool online) override { online_ = online; }
    // The command is sent in order before the plan that names the style, on
    // the same link; the engine's refusal of a range arrives as its reply.
    bool register_style(const std::string& report_json, std::string& tag,
                        std::string& error) override;

    // Tests only: blocks until a started child has ended.
    void wait_for_child();

private:
    RefxOutcome finish();

    std::string exe_;
    Send send_;
    bool online_ = false;
    std::string report_, err_;
    std::unique_ptr<platform::ChildProcess> child_;
    bool cancelled_ = false;
};

}  // namespace sonora::ui
