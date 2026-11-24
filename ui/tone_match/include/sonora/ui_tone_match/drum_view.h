// SPDX-License-Identifier: GPL-3.0-or-later
//
// What the Tone Match Drum window shows, as plain data (docs/design/
// tone-match-drum.md). Like tone_match_view.h, the window draws this and
// decides nothing: every state, string and enabled flag is computed in
// DrumModel and checked by a test, so the QML stays a drawing.
//
// Only what the baseline engine (tonematch-drum, ADR-0326) produces is here.
// Shape, Timbre, Voice, Exact capture (a processed print) and hit exclusion
// are not offered: a control for a stage that does not exist would lie.
#pragma once

#include <string>
#include <vector>

#include "sonora/ui_tone_match/neural_view.h"
#include "sonora/ui_tone_match/tone_match_view.h"

namespace sonora::ui_tone_match {

enum class DrumState {
    Empty,
    RefInvalid,
    RefTooShort,
    NoRegion,
    RegionSilent,
    NoSource,
    NoModel,
    Ready,
    Searching,
    Matched,
    PartlyMatched,
    BudgetReached,
    NotReached,
    TooFewHits,
    Cancelled,
    Interrupted,
    Error,
    Edited,
    NotEnoughSlots,
    Applied,
};

const char* drum_state_name(DrumState s) noexcept;

// One detected hit of a strip: used, or why not (the analyzer's words).
struct HitChip {
    int number = 0;       // 1.. among the used hits, in time order; 0 when not used
    std::string label;    // "1  12.03 s"; "12.51 s" for an unused hit
    bool used = false;
    std::string reason;   // empty when used
    std::string peak;     // "-6.2 dB"
};

struct HitStrip {
    std::string title;  // "Reference hits" / "Your hits"
    std::vector<HitChip> chips;
    std::string count_text;  // "8 used of 14 hits (min 4)"
};

struct DrumEnabled {
    bool choose_file = false;
    bool handles = false;
    bool suggest = false;
    bool use_region = false;
    bool class_select = false;
    bool mix_toggle = false;
    bool isolation = false;
    bool backend = false;
    bool choose_track = false;
    bool match = false;
    bool stop = false;
    bool good_enough = false;
    bool ab = false;
    bool apply = false;
    bool cancel = false;
    bool open_insert_panel = false;
    bool close = false;
};

struct DrumView {
    DrumState state = DrumState::Empty;
    std::string status;
    bool held = false;  // a refusal the operator must see, until the state changes
    DrumEnabled enabled;

    std::string cls;          // "kick" / "snare"
    std::string title;        // "Tone Match Drum  -  Kick"
    std::string source_text;  // "Your track  kick.wav  (20.0 s)"
    bool force_mix = false;
    bool good_enough = true;
    std::string mode_text;  // "Detected by the analyzer" before; "Mixed song" / "Isolated stem" after
    std::string isolation_note;

    bool show_progress = false;
    std::string progress_text;  // "Evaluations 132 / 400"
    int evaluation = 0;
    int budget = 0;

    BadgeView badge;  // the measured tier, after a result
    bool show_badge = false;
    std::vector<std::string> tier_notes;  // why a row dropped the tier, verbatim
    std::vector<MeterView> meters;
    int within_count = 0;
    // The body's tuning is a residual the chain cannot reach: never red.
    std::string body_pitch_note;
    std::string chain_title;
    std::vector<CardView> cards;
    HitStrip reference_hits;
    HitStrip owner_hits;
    bool show_hits = false;
    std::string ab_note;
};

}  // namespace sonora::ui_tone_match
