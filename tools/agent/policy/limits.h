// SPDX-License-Identifier: GPL-3.0-or-later
//
// The safety limits of ADR-0338 (ai.agent_protocol §3.4), server side. The
// engine enforces the same table again; neither trusts the other or the
// model.
#pragma once

#include <cstdint>

namespace sonora::agent::policy {

struct Range {
    double min = 0;
    double max = 0;
};

struct Limits {
    Range track_fader_db{-60.0, 6.0};
    Range master_fader_db{-6.0, 0.0};
    Range send_db{-60.0, 0.0};
    // Sum of absolute fader moves on one strip over one agent session.
    double max_strip_change_db = 12.0;
    double max_wet_return_pct = 100.0;
    double max_wet_insert_pct = 30.0;
    double min_return_highpass_hz = 60.0;
    double max_eq_gain_db = 12.0;
    double max_eq_gain_master_db = 6.0;
    double max_makeup_db = 12.0;
    double max_ceiling_dbtp = -0.5;

    int max_staged_ops = 256;  // kMaxCompoundMembers: one undo step
    int max_tool_calls = 200;
    int max_measure_renders = 30;
    std::int64_t max_wall_ms = 20 * 60 * 1000;
    int max_calls_per_second = 20;
};

}  // namespace sonora::agent::policy
