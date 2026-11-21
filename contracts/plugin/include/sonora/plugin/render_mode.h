// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// ============================================================================
//  Render mode, HostControl wire 6 (ADR-0305). Owned like host_control.h.
// ============================================================================
//
// The offline bounce spawns its OWN host per insert chain (never the live
// session's) and, before Load, tells it SetRenderMode{render = true}. The
// region layout (protocol.h, layout 1) does not move; what changes is who
// waits:
//
//  - The host is not paced by a timer and reads no deadline: it processes
//    block N as soon as submitted_block reaches N, however long that takes,
//    and never self-kills a slow block on its own heartbeat. The engine
//    gives each render host its OWN clock region, in WakeMode::Futex, so a
//    submit wakes that host alone (R0, 2026-11-20: one shared tick with
//    wake_all cost 2 to 6 times the wall time at 8 to 32 hosts).
//  - The engine side (the bounce thread, never an audio thread) submits
//    block N and then waits for completed_block == N: a bounded spin, then a
//    futex wait on done_word with a wall timeout (10 s per block). A timeout
//    or a host exit aborts the bounce naming the plug-in (current_instance,
//    refusal_instance); nothing is kept.
//  - So Outcome Missed cannot happen in render mode: an engine that would
//    count a miss on a render channel has broken this contract.
//  - VST3 is set up and run with kOffline (a plug-in that refuses it is
//    retried with kRealtime, still waited). LV2 has no offline flag: its
//    worker runs synchronously at the end of each run, so a reply is never a
//    block late; an LV2 plug-in cannot tell it is rendering offline.
//
// A host on wire 5 never sees this message: it refuses the wire 6
// EngineHello (exit kHostExitIncompatible) and the start-up `--version`
// check has already disabled hosting, so offline with inserts falls back to
// the refusal at bounce check, loudly, before any file is opened.
//
// Not on any audio thread; allocates like the rest of HostControl.

#include "sonora/plugin/host_control.h"

#include <string>
#include <string_view>

namespace sonora::plugin::control {

// Engine -> host, at most once, after EngineHello and before Load.
// `render` false is the live behaviour and is what a host does without the
// message; it is on the wire so a test can say it explicitly.
struct SetRenderMode {
    bool render = true;
};

void encode(const SetRenderMode& m, std::string& out);
bool decode(std::string_view bytes, SetRenderMode& out, std::string& error);

// The ordering rule, for the host's reader and the fakes: feed it every
// engine message type in arrival order. False is a protocol error (the host
// exits kHostExitUsage): SetRenderMode before EngineHello, after Load, or a
// second one. Only the render-mode rule lives here; host_control.h's own
// ordering rules are checked where they always were.
class RenderModeGate {
public:
    bool accept(Type t) noexcept {
        switch (t) {
        case Type::EngineHello:
            hello_ = true;
            return true;
        case Type::SetRenderMode:
            if (!hello_ || loaded_ || set_) return false;
            set_ = true;
            return true;
        case Type::Load:
            loaded_ = true;
            return true;
        default:
            return true;
        }
    }

private:
    bool hello_ = false;
    bool loaded_ = false;
    bool set_ = false;
};

}  // namespace sonora::plugin::control
