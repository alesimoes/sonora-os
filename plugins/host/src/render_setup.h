// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// The host's side of SetRenderMode (contracts/plugin render_mode.h,
// ADR-0305): what may come between EngineHello and Load, and what render
// mode asks of the clock. main.cpp's serve() is the only caller.

#include "control.h"
#include "sonora/plugin/protocol.h"
#include "sonora/plugin/render_mode.h"

#include <cstdint>
#include <string>

namespace sonora::plugin_host {

enum class PreLoad {
    Ok,         // `load` holds the message that must be Load
    NoMessage,  // nothing came in time, or the engine closed its end
    Protocol,   // `why` says which ordering rule the engine broke
};

// After EngineHello (already fed to `gate`): an optional SetRenderMode, then
// the next message, which the caller decodes as Load. `render` is left as it
// was when no SetRenderMode came. Every message read goes through `gate`, so
// a second SetRenderMode here is refused like one after Load.
PreLoad read_until_load(ControlLink& link, plugin::control::RenderModeGate& gate, uint64_t timeout_ns,
                        bool& render, std::string& load, std::string& why);

// Render mode is woken by its own clock's futex, never paced by a timer
// (ADR-0305 §3): a timer clock there is an engine bug, refused at load
// rather than rendered at the timer's pace.
bool render_clock_ok(plugin::WakeMode mode, std::string& why);

}  // namespace sonora::plugin_host
