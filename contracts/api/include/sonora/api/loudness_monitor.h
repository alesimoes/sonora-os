// SPDX-License-Identifier: GPL-3.0-or-later
//
// The loudness monitor's two commands (ADR-0354, protocol 120). One tap
// watches one strip; its readings and scope are in the state block (layout
// 14, scope_ring.h and state_monitor.h).
//
//   Command "loudness.monitor.source"  argument encode_monitor_source():
//       "off", "master", "bus:<n>" or "track:<n>", n decimal from 0: a
//       track index (CommandRequest::target's numbering) or a bus index in
//       display order. Failed, with the engine's words, for a strip the
//       session does not have. Selecting resets the tap's gates. The tap
//       follows its track or bus through a reorder and turns itself off when
//       the strip is removed. Off is the default and at session open.
//   Command "loudness.monitor.reset"   no argument: the tap's integrated,
//       LRA and true-peak hold start again, the scope keeps its source.
#pragma once

#include <cstdint>
#include <string>

#include "sonora/api/messages.h"
#include "sonora/api/scope_ring.h"

namespace sonora::api {

inline constexpr const char* kCommandLoudnessMonitorSource = "loudness.monitor.source";
inline constexpr const char* kCommandLoudnessMonitorReset = "loudness.monitor.reset";

struct SetLoudnessMonitorSource {
    MonitorSourceKind kind = MonitorSourceKind::Off;
    std::uint32_t strip_id = 0;   // Bus and Track only; 0 otherwise

    bool operator==(const SetLoudnessMonitorSource& o) const {
        return kind == o.kind && strip_id == o.strip_id;
    }
};

struct ResetLoudnessMonitor {};

// Off and Master ignore strip_id and encode without it.
std::string encode_monitor_source(const SetLoudnessMonitorSource& source);
// False, with `why`, for an unknown kind, a missing, signed, non-decimal or
// out-of-range index, or trailing text.
bool decode_monitor_source(const std::string& text, SetLoudnessMonitorSource& out,
                           std::string& why);

inline CommandRequest monitor_source_request(const SetLoudnessMonitorSource& source) {
    CommandRequest r;
    r.command = kCommandLoudnessMonitorSource;
    r.argument = encode_monitor_source(source);
    return r;
}

inline CommandRequest monitor_reset_request(const ResetLoudnessMonitor&) {
    CommandRequest r;
    r.command = kCommandLoudnessMonitorReset;
    return r;
}

}  // namespace sonora::api
