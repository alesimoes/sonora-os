// SPDX-License-Identifier: GPL-3.0-or-later
//
// What the Mix Balance window shows, as plain data (docs/design/mix-balance-window.md,
// ADR-0315). The window draws this and decides nothing: every state, string
// and enabled flag of the spec's section 4 is computed in MixBalanceModel and
// checked by a test per row. The verdict tone and the parameter cells are
// Tone Match's own types, so a red meter means the same in both windows.
#pragma once

#include <string>
#include <vector>

#include "sonora/ui_tone_match/tone_match_view.h"

namespace sonora::ui_mix_balance {

using ui_tone_match::CellParam;
using ui_tone_match::CellSection;
using ui_tone_match::Tone;

enum class State {
    Empty,
    Ready,
    NoReference,
    RefInvalid,
    RefTooShort,
    NoRender,
    Analysing,
    Nothing,
    Balanced,
    Partly,
    LimitStop,
    Budget,
    Cancelled,
    Interrupted,
    Error,
    Edited,
    LoudnessNotHeld,
    NotEnoughSlots,
    Applied,
};

const char* state_name(State s) noexcept;

// Levels: the fader moves alone. All and Tracks carry them too.
enum class Scope { All, Bus, Tracks, Levels };
const char* scope_name(Scope s) noexcept;

struct ScopeRow {
    std::string id;
    std::string name;
    std::string role;  // "Other" until a role model exists; never parsed from the name
    bool selected = true;
    bool leader = false;
};

struct BandRowView {
    std::string name;    // "150-400 Hz"
    std::string before;  // tilt-free dB, "-" when not measured
    std::string now;
    std::string target;  // "-" when the target values are not at hand
    std::string tol;     // "+-2.0"
    Tone tone = Tone::None;
    std::string word;
    std::string chip;  // "CLOSE +2.6 dB"
    std::string note;  // the limit that stopped the band; empty when within
    double before_pos = 0.0;  // -1..1 along the -4..+4 dB bar, around the target
    double now_pos = 0.0;
    bool has_target = false;
};

struct MetricRowView {
    std::string name;     // Masking, Band dynamics, Crest, Loudness
    std::string readout;  // "worst Pad"
    std::string limit;    // "limit 4 dB"
    Tone tone = Tone::None;
    std::string word;
    std::string chip;
    std::string note;
    double fill = 0.0;  // 0..1: distance / (2 x tolerance)
};

struct PairRowView {
    std::string names;      // "Bass masks Pad"
    std::string band;       // "150-400 Hz"
    std::string contested;  // "34 % to 12 %"
    Tone tone = Tone::None;
    std::string word;
    bool leader_kept = false;
};

struct LimitChipView {
    std::string name;  // "GR 4 dB"
    std::string used;  // "2.1", "-" when the report does not carry it
    double fraction = 0.0;
    bool at_limit = false;
};

struct StepView {
    int index = 0;
    std::string title;   // "EQ", "Multiband"
    std::string reason;  // the analyzer's own words
    std::string summary1, summary2;
    bool edited = false;
    std::vector<CellSection> sections;
};

// One proposed fader move; the operator accepts or leaves each.
struct LevelRowView {
    std::string id;
    std::string name;
    std::string from, to;  // the fader now and after, "-6.0 dB"
    std::string change;    // "+3.0 dB"
    std::string reason;
    bool accepted = true;
};

struct CardView {
    std::string key;    // "bus" or the track id
    std::string label;  // "Bus", "Track"
    std::string name;
    std::string steps_text;    // "2 steps"
    std::string not_proposed;  // "Multiband not proposed: no measured gain above tolerance."
    bool caution = false;      // not enough free slots
    bool folded = false;
    std::vector<StepView> steps;
};

struct Enabled {
    bool analyse = false;
    bool stop = false;
    bool scope = false;  // checkboxes, stars, All, None, region
    bool target = false;
    bool choose_file = false;
    bool ab = false;
    bool apply = false;
    bool cancel = false;
    bool open_insert_panel = false;
    bool close = false;
    bool loudest = false;
    bool levels = false;  // accepting or leaving a fader move
    bool help = true;
};

struct View {
    State state = State::Empty;
    std::string status;
    bool held = false;  // a refusal stays until the state changes
    Enabled enabled;

    // target
    std::string genre;  // the chosen word, "auto" included (a choice, not a stored value)
    bool reference_mode = false;
    std::string reference_name;
    bool provisional_line = false;
    std::string provisional_text;
    std::string resolved_note;  // "Auto: nearest is Rock"
    bool nc_tag = false;

    // scope
    std::vector<ScopeRow> tracks;
    std::string scope_count;  // "Tracks 38 of 40 selected"
    std::string role_note;    // "Role model not installed, using rules."
    std::string region_text;  // "Region 0:00.0 to 3:42.1"
    double region_start_s = 0.0, region_end_s = 0.0;

    // progress
    bool show_progress = false;
    std::string progress_text;
    bool best_so_far = false;

    // report
    bool has_report = false;
    std::vector<BandRowView> bands;
    std::vector<MetricRowView> metrics;
    std::string band_head;  // "BUS BALANCE"
    std::vector<PairRowView> pairs;
    std::string pairs_title;  // "MASKING PAIRS  6 of 14 shown"
    bool pairs_more = false;

    // proposal
    std::string proposal_title;  // "PROPOSAL" / "PROPOSAL  none"
    std::vector<LimitChipView> limits;
    std::vector<LevelRowView> levels;
    std::vector<CardView> cards;
    int folded_more = 0;  // cards past the eighth start folded: "Show n more"

    // footer
    Scope apply_scope = Scope::All;
    bool ab_with = false;
    std::string gain_text;
    std::string ab_note;
};

}  // namespace sonora::ui_mix_balance
