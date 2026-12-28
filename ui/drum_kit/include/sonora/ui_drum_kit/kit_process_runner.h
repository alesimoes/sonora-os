// SPDX-License-Identifier: GPL-3.0-or-later
//
// The production KitRunner: `sonora-analyze drum-kit ...` as a child process.
// Exit codes (ADR-0046): 0 written, 1 failed, 2 usage, 130 cancelled.
#pragma once

#include <memory>
#include <string>

#include "sonora/ui_drum_kit/kit_runner.h"

namespace sonora::ui_drum_kit {

// `exe` empty: env SONORA_ANALYZE_EXE, else sonora-analyze next to the running
// binary; it must exist (else null, with `why`). The child's messages go to
// files in `work_dir`.
std::unique_ptr<KitRunner> make_kit_process_runner(const std::string& exe, const std::string& work_dir,
                                                   std::string& why);

// Why a run failed, out of what it wrote to its error stream: the last line,
// since the progress goes to the same stream before it, without the command's
// name in front.
std::string failure_sentence(const std::string& errors);

}  // namespace sonora::ui_drum_kit
