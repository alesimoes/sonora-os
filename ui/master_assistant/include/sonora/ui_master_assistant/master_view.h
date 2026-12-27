// SPDX-License-Identifier: GPL-3.0-or-later
//
// What the Master Assistant window shows, as plain data
// (docs/design/master-assistant-window.md, ADR-0318). The window draws this
// and decides nothing: every state, string and enabled flag of the spec's
// section 4 is computed in MasterModel and checked by a test per row, so the
// QML stays a drawing.
#pragma once

#include <string>
#include <vector>

namespace sonora::ui_master {

enum class State {
    NoSource,  // no mix file chosen yet
    Empty,     // inputs valid, nothing analysed
    NoAudio,
    NoRegion,
    NoReference,
    RefUnreadable,
    RefTooShort,
    Analysing,
    Matched,
    PartlyMatched,
    BudgetReached,
    CrestLimit,
    FixInMix,
    AlreadyDense,
    Edited,
    Cancelled,
    Interrupted,
    Error,
    Applied,
};

const char* state_name(State s) noexcept;

// WITHIN, CLOSE, BEYOND (the analyzer's green, amber, red); None = not
// measured, never drawn as zero.
enum class Tone { None, Within, Close, Beyond };

const char* tone_word(Tone t) noexcept;

struct Tile {
    std::string value;    // "-18.4 LUFS"
    std::string caption;  // "6.4 dB to target"
    std::string chip;     // WITHIN / CLOSE / BEYOND, empty for information
    Tone tone = Tone::None;
};

// One 1/3-octave column of the chart.
struct BandBar {
    int hz = 0;
    bool valid = false;  // an unmeasured band is an empty slot, never zero
    double deviation_db = 0.0;
    bool has_before = false;
    double before_db = 0.0;
    double tolerance_db = 0.0;
    Tone tone = Tone::None;
    bool fix_in_mix = false;  // beyond 6 dB
    std::string tip;
};

// A line of the cost panel, the stereo row or the measures list.
struct RowView {
    std::string label;
    std::string readout;
    std::string chip;
    Tone tone = Tone::None;
    std::string note;  // why, for an amber or red row
};

struct CardView {
    int step = -1;
    std::string role;
    std::string name;
    std::vector<std::string> lines;  // up to 4 readouts
    bool edited = false;
    bool pruned = false;  // "Not needed": the step is absent from the plan
    std::string pruned_text;
    bool ghosted = false;  // "already dense": a report only
};

struct Enabled {
    bool choose_source = false;
    bool target = false;
    bool scope = false;
    bool curve = false;
    bool analyse = false;
    bool stop = false;
    bool apply = false;
    bool ab = false;
    bool cancel = false;
    bool close = false;
    bool open_mix_balance = false;
    bool open_master_strip = false;
    bool help = true;
};

struct View {
    State state = State::NoSource;
    std::string status;
    bool held = false;  // a refusal the operator must see, held until the state changes
    Enabled enabled;

    // target, scope, curve
    std::string source_name;
    std::string destination;  // sonora, streaming, album, broadcast, custom
    double lufs = -12.0;
    double ceiling_dbtp = -2.0;
    std::string target_text;
    bool scope_region = false;
    std::string region_text;
    bool curve_reference = false;
    std::string low_end;     // "curve", "keep", "more"
    std::string curve_text;  // "Curve: Sonora" / "Curve: reference, <file>"

    // progress
    bool show_progress = false;
    int phase = 0;  // 1..3
    int phase_count = 3;
    int evaluation = 0;
    int budget = 0;
    std::string progress_text;  // "2 of 3 Searching  132 / 300"
    double progress_fraction = 0.0;

    // diagnosis
    bool has_diagnosis = false;
    std::vector<Tile> tiles;
    std::vector<BandBar> bands;
    std::string worst_band;
    std::vector<RowView> stereo;

    // cost: always present, "-" before a result
    std::vector<RowView> cost;
    std::string dynamic_line;

    // measures with their reasons
    std::vector<RowView> measures;

    // chain
    std::string chain_title;
    std::vector<CardView> cards;
    bool show_fix = false;
    std::string fix_title;
    std::string fix_reason;
    std::vector<std::string> fix_more;

    // footer
    bool ab_after = false;
    bool matched_badge = false;
    std::string gain_text;
    std::string ab_note;  // why A/B is off, when it is
    std::string mix_balance_tip;
    std::string applied_label;  // the undo step's name once applied
};

}  // namespace sonora::ui_master
