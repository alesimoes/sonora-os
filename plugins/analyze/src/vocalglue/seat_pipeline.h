// SPDX-License-Identifier: GPL-3.0-or-later
//
// `sonora-analyze vocalglue seat` end to end (ADR-0312 §1): the session, the
// vocal and the bed over the analysed region, the optional reference, the
// search, the report, and the A/B preview files. Messages go to stderr, the
// report to --out or stdout. The session's files are only ever read.
//
// Exit codes (ADR-0046): 0 report written (red verdicts included), 1 failed,
// 130 cancelled with no file written.
#pragma once

#include <atomic>
#include <string>

namespace sonora::analyze::vocalglue {

constexpr double kSeatRegionSeconds = 30.0;  // the default analysed region (plan §12)
constexpr double kSeatMinRegionSeconds = 5.0;

struct SeatOptions {
    std::string session;  // a session file, or the folder holding one
    std::string track;    // the vocal: track id (decimal) or exact name
    std::string ref;      // a vocal-in-a-mix file; empty = the built-in curve
    double ref_from_s = 0.0, ref_to_s = 0.0;  // its region; required with ref
    double at_from_s = 0.0, at_to_s = 0.0;    // the session's region; both 0 = the densest 30 s
    std::string out;      // the report; empty = stdout
    std::string ab_dir;   // when set: A.wav, B.wav at matched loudness and seat_ab.json
    bool ducking = false; // light ducking of the bed by the vocal (off by default)
    std::string duck_bus; // the bus the ducking compressor goes on (id or name); required with ducking
    int budget = 0;       // 0 = the contract's (40 under SONORA_DSP_QUICK)
};

int run_seat(const SeatOptions& options, const std::atomic<bool>& cancel);

}  // namespace sonora::analyze::vocalglue
