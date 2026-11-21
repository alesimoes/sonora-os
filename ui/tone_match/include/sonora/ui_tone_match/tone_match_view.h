// SPDX-License-Identifier: GPL-3.0-or-later
//
// What the Tone Match window shows, as plain data (docs/design/tone-match.md,
// ADR-0309). The window draws this and decides nothing: every state, string
// and enabled flag of the spec's section 4 is computed in ToneMatchModel and
// checked by a test per row, so the QML stays a drawing.
#pragma once

#include <string>
#include <vector>

namespace sonora::ui_tone_match {

enum class State {
    Empty,
    RefInvalid,
    RefTooShort,
    NoRegion,
    RegionSilent,
    NoDi,
    NoModel,
    Ready,
    Analysing,
    Matched,
    PartlyMatched,
    BudgetReached,
    NoCaptures,
    Cancelled,
    Interrupted,
    Error,
    Edited,
    NotEnoughSlots,
    Applied,
};

const char* state_name(State s) noexcept;

// WITHIN, CLOSE, BEYOND (the analyzer's green, amber, red); None = not
// measured, which is never drawn as a zero.
enum class Tone { None, Within, Close, Beyond };

const char* tone_word(Tone t) noexcept;

struct RowView {
    std::string label;      // "Harmonics H2 to H7 (max)"
    std::string readout;    // "4.1 dB"
    std::string tolerance;  // "3.0 dB"
    Tone tone = Tone::None;
};

struct MeterView {
    std::string name;      // Spectrum, Cab, Distortion, Dynamics, Fizz
    Tone tone = Tone::None;
    std::string word;      // WITHIN / CLOSE / BEYOND, empty when not measured
    std::string readout;   // the worst row's value, "not measured" when none
    double fill = 0.0;     // distance / (2 x tolerance), 0..1
    std::string note;      // the analyzer's residual note of the worst row
    bool best_so_far = false;
    bool greyed = false;  // an edit after the match: the residuals are the search's, not the edit's
    std::vector<RowView> rows;
};

struct CellParam {
    std::string key;  // the plugin's parameter id
    std::string name;
    double value = 0.0;
    double min = 0.0;
    double max = 1.0;
    bool log = false;
    int choices = 0;  // > 1: a stepped choice
    std::vector<std::string> labels;
    std::string unit;  // "dB", "Hz"; "" for a choice
    double default_value = 0.0;
};

struct CellSection {
    std::string name;  // "" for the plugin's only group
    std::vector<CellParam> params;
};

struct CardView {
    int step = -1;     // index into the proposal; -1 for the ghost
    std::string role;  // Pre EQ, Saturator, Amp, Cab, Post EQ
    std::string name;  // our plugin's name; the capture / IR id verbatim
    std::string readout1;
    std::string readout2;
    bool edited = false;
    bool nc_tag = false;  // "NC model" (spec 2.6)
    bool ghost = false;   // "No amp" / "no captures installed"
    std::string ghost_text;
};

// Which controls the state leaves enabled (spec section 4).
struct Enabled {
    bool choose_file = false;
    bool handles = false;
    bool suggest = false;
    bool use_region = false;
    bool class_select = false;
    bool isolation = false;
    bool backend = false;
    bool record_di = false;
    bool choose_di = false;
    bool match = false;
    bool stop = false;
    bool ab = false;
    bool apply = false;
    bool cancel = false;
    bool open_insert_panel = false;
    bool close = false;
    bool help = true;
};

struct View {
    State state = State::Empty;
    std::string status;
    // A refusal the operator must see: the window holds it until the state
    // changes, never the shell's 2.5 s status line.
    bool held = false;
    Enabled enabled;

    // reference block
    std::string reference_name;
    double length_s = 0.0;
    bool region_confirmed = false;
    bool region_suggested = false;
    double region_start_s = 0.0;
    double region_end_s = 0.0;
    std::string region_text;   // "Region 20.0 s  (5.0 to 30.0 s)"
    std::string di_text;       // the DI take readout
    std::string backend_text;  // "HPSS (local)" / "ML stem model"
    bool isolation_on = true;
    bool backend_ml = false;
    bool ml_available = false;
    bool backend_marked = false;  // the combo's "not installed" mark
    std::string kick_snare_tooltip;

    // results area
    bool show_progress = false;
    int evaluation = 0;
    int budget = 0;
    std::string progress_text;  // "Evaluations 132 / 400"
    std::vector<MeterView> meters;
    int within_count = 0;
    std::string chain_title;  // "PROPOSED CHAIN" / "PROPOSED CHAIN - best so far"
    std::vector<CardView> cards;
    bool any_nc_tag = false;

    // footer
    bool ab_mine = false;
    std::string gain_text;  // "Matched to reference: -1.2 dB"
    std::string ab_note;    // why A/B is off, when it is
};

}  // namespace sonora::ui_tone_match
