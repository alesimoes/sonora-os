// SPDX-License-Identifier: GPL-3.0-or-later
#include "render_setup.h"

namespace sonora::plugin_host {

namespace pc = plugin::control;

namespace {

// One message through the gate. False with `why` set when it breaks the
// ordering; a message type it cannot read is left for the Load decode.
bool admit(pc::RenderModeGate& gate, const std::string& m, pc::Type& t, std::string& why) {
    if (!pc::peek_type(m, t)) return true;
    if (gate.accept(t)) return true;
    why = t == pc::Type::SetRenderMode ? "a second SetRenderMode (render_mode.h: at most one, before Load)"
                                       : "a message out of the handshake's order";
    return false;
}

}  // namespace

PreLoad read_until_load(ControlLink& link, pc::RenderModeGate& gate, uint64_t timeout_ns, bool& render,
                        std::string& load, std::string& why) {
    std::string m;
    if (!link.next(m, timeout_ns)) return PreLoad::NoMessage;
    pc::Type t = pc::Type::Load;
    if (!admit(gate, m, t, why)) return PreLoad::Protocol;
    if (t == pc::Type::SetRenderMode) {
        pc::SetRenderMode mode;
        std::string error;
        if (!pc::decode(m, mode, error)) {
            why = "a malformed SetRenderMode: " + error;
            return PreLoad::Protocol;
        }
        render = mode.render;
        if (!link.next(m, timeout_ns)) return PreLoad::NoMessage;
        if (!admit(gate, m, t, why)) return PreLoad::Protocol;
    }
    load = std::move(m);
    return PreLoad::Ok;
}

bool render_clock_ok(plugin::WakeMode mode, std::string& why) {
    if (mode == plugin::WakeMode::Futex) return true;
    why = "SetRenderMode needs a clock in futex wake mode, the render host's own (ADR-0305); this one is "
          "timer-paced";
    return false;
}

}  // namespace sonora::plugin_host
