// SPDX-License-Identifier: GPL-3.0-or-later
//
// What the Tone Match Drum window shows, as plain data
// (docs/design/tone-match-drum.md, ADR-0325). The window draws this and
// decides nothing: every state, string and enabled flag of the spec's
// section 6 is computed in DrumMatchModel and checked by a test per row.
#pragma once

#include <string>
#include <vector>

#include "sonora/ui_tone_match/tone_match_view.h"

namespace sonora::ui_tone_match {

enum class DrumState {
    Empty,
    RefInvalid,
    RefTooShort,
    NoRegion,
    RegionSilent,
    NoSource,
    NeedsClass,
    StemMissing,
    PrintMissing,
    Ready,
    Running,
    Matched,
    PartlyMatched,
    StoppedAtBudget,
    NotReached,
    TooFewHits,
    ClassMismatch,
    PrintMismatch,
    Cancelled,
    Interrupted,
    Error,
    Edited,
    NoFreeSlot,
    Applied,
};

const char* drum_state_name(DrumState s) noexcept;

// One sub-row of a feature group, shown when the group is expanded.
struct DrumRowView {
    std::string label;      // "Rise 10-90 %"
    std::string residual;   // "0.3 ms"
    std::string tolerance;  // "0.5 ms"
    Tone tone = Tone::None;
    std::string note;
};

// One group of the feature table (Attack, Body, Sub, ...).
struct DrumMeterView {
    std::string id;        // "attack", "body", "sub", "click_wires", "ring", "decay", "spectrum", ...
    std::string name;      // "Attack"
    Tone tone = Tone::None;
    // WITHIN / CLOSE / BEYOND, RESIDUAL for a known limit, empty when not measured.
    std::string word;
    bool residual = false;
    std::string readout;   // the worst row's residual, "not measured" when none
    std::string tolerance;
    double fill = 0.0;     // distance / (2 x tolerance), 0..1
    std::string note;
    bool best_so_far = false;
    bool greyed = false;  // an edit after the match: the residuals are the search's
    std::vector<DrumRowView> rows;
};

// A clean hit's chip or an excluded onset's tick on the waveform.
struct HitChipView {
    int index = 0;            // 1.. in time order for a chip, 0 for a tick
    double onset_s = 0.0;     // in the file
    double position = 0.0;    // 0..1 inside the region
    std::string label;        // "1  0.42 s" (time from the region's start)
    bool chip = false;        // a clean hit with a checkbox; false: a grey tick
    bool used = false;
    bool playing = false;
    std::string reason;       // why it is not used, verbatim
};

struct ModeSegmentView {
    std::string id;     // "capture", "isolated", "mix"
    std::string letter; // "C", "S", "M"
    std::string name;   // "Exact capture", "Isolated stem", "Mixed song"
    std::string tier;   // the tier the case can reach: "Exact capture", "Matched", "Approximate"
    bool enabled = false;
    bool selected = false;
};

struct DrumStageCardView {
    std::string role;  // "Gate", "EQ pre", ..., "TIMBRE (neural)", "VOICE"
    std::string name;
    std::string readout1;
    std::string readout2;
    bool edited = false;
    bool nc_tag = false;
    bool ghost = false;
    std::string ghost_text;
    std::string tooltip;
    // Voice only: no controls, never focusable (spec 5.3, 7.10).
    bool disabled = false;
    bool focusable = true;
};

struct DrumEnabled {
    bool choose_file = false;
    bool handles = false;
    bool suggest = false;
    bool use_region = false;
    bool class_select = false;
    bool source = false;
    bool mode = false;
    bool print = false;
    bool isolation = false;
    bool backend_stem = false;
    bool backend_hpss = false;
    bool hits = false;
    bool good_enough = false;
    bool match = false;
    bool stop = false;
    bool ab = false;
    bool apply = false;
    bool apply_native = false;
    bool open_insert_panel = false;
    bool cancel = false;
    bool close = false;
    bool help = true;
};

struct DrumView {
    DrumState state = DrumState::Empty;
    std::string status;
    // A refusal the operator must see: the window holds it until the state
    // changes, never the shell's 2.5 s status line.
    bool held = false;
    DrumEnabled enabled;

    std::string title;       // "Tone Match Drum  -  Kick"
    std::string cls;         // "kick" | "snare"
    bool class_caution = false;
    std::string class_hint;  // why the class is not confirmed

    // reference block
    std::string reference_name;
    double length_s = 0.0;
    bool region_confirmed = false;
    bool region_suggested = false;
    double region_start_s = 0.0;
    double region_end_s = 0.0;
    std::string region_text;
    std::string source_text;   // "your track, 20.0 s from 42.1 s"
    bool source_error = false;

    // mode
    std::vector<ModeSegmentView> modes;
    bool is_mix = false;
    std::string detected_text;  // "Detected: isolated stem"; empty before a run
    bool print_visible = false;
    std::string print_text;
    bool print_error = false;

    // isolation
    std::string isolation_note;    // "HPSS (local) limits the level to Approximate." / "Not used: ..."
    bool isolation_note_caution = false;
    bool backend_stem = false;     // the stem model is the choice
    bool stem_available = false;
    bool backend_marked = false;   // chosen and not installed
    std::string stem_name;         // the manifest's display name, verbatim
    bool nc_tag = false;
    std::string used_backend;      // "Used: HPSS (local)" after a run

    // hits
    bool hits_available = false;
    std::string hits_note;         // why there is no strip, when there is none
    std::vector<HitChipView> hits; // chips and ticks, in time order
    std::string hit_count_text;    // "8 used of 9 clean (min 4)"
    bool hit_preview_available = false;

    // progress and report
    bool show_progress = false;
    std::string progress_label;    // "Fitting Shape, step 2 of 4"
    double progress_fraction = 0.0;
    bool good_enough = true;
    std::string tier_text;         // "Matched (S)"
    std::vector<DrumMeterView> meters;
    bool show_pitch = false;
    DrumMeterView pitch;           // the Body pitch row (spec 4.2)

    // stages
    std::vector<DrumStageCardView> shape;
    DrumStageCardView timbre;
    DrumStageCardView voice;
    bool any_nc_tag = false;

    // footer
    std::string ab_choice = "reference";  // reference | mine | native
    bool in_context = false;
    std::string gain_text;
    std::string ab_note;
    std::string apply_note;
};

}  // namespace sonora::ui_tone_match
