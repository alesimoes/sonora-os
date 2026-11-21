// SPDX-License-Identifier: GPL-3.0-or-later
//
// Value checks for the write tools (slice T3 calls them per argument).
// Outside a range is refused, never clamped: a clamp would hide the model's
// error, and the message names the range so the model corrects itself.
#pragma once

#include <map>
#include <string>

#include "../ssp/call_gate.h"
#include "limits.h"

namespace sonora::agent::policy {

enum class StripKind { Track, Bus, Master };

ssp::Admission check_fader_db(const Limits& l, StripKind kind, double db);
ssp::Admission check_send_db(const Limits& l, double db);
ssp::Admission check_eq_gain_db(const Limits& l, bool on_master, double db);
ssp::Admission check_makeup_db(const Limits& l, double db);
ssp::Admission check_ceiling_dbtp(const Limits& l, double dbtp);
ssp::Admission check_wet_pct(const Limits& l, bool on_return, double pct);
ssp::Admission check_return_highpass_hz(const Limits& l, double hz);

// The per-session cap on how far the agent moves one fader, summed over
// moves so ten 2 dB steps cannot walk a strip 20 dB.
class StripChangeBudget {
public:
    explicit StripChangeBudget(const Limits& l) : limits_(l) {}

    // Checks a move of `from_db` -> `to_db` on `strip` (an opaque ssp id)
    // without spending it.
    ssp::Admission check(const std::string& strip, double from_db,
                         double to_db) const;
    void spend(const std::string& strip, double from_db, double to_db);
    void reset() { spent_.clear(); }

private:
    const Limits& limits_;
    std::map<std::string, double> spent_;
};

}  // namespace sonora::agent::policy
