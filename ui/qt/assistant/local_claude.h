// SPDX-License-Identifier: GPL-3.0-or-later
//
// The app's ClaudeEngine (ADR-0332): the operator's own `claude -p` through
// the POSIX launcher, with the clock, launcher and worker threads it needs
// owned beside it. Where the build has no launcher (the portable UI build) it
// is an engine that reports NotInstalled and starts nothing.
#pragma once

#include <memory>

#include "sonora/assistant/claude_engine.h"

namespace sonora::ui {

std::unique_ptr<assistant::ClaudeEngine> make_local_claude_engine();

}  // namespace sonora::ui
