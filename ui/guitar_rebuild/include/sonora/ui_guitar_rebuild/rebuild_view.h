// SPDX-License-Identifier: GPL-3.0-or-later
//
// What the Guitar Rebuild window draws (docs/design/guitar-rebuild.md): plain
// data the model fills and the QML reads. Every sentence, flag and verdict is
// decided in the model; the window only shows them.
#pragma once

#include <string>
#include <vector>

namespace sonora::ui_guitar_rebuild {

enum class State {
    IdleNoReference, IdleNoRegion, IdleNoBus, IdleReady, Analysing,
    ResultMatched, ResultPartly, ResultNoChange,
    RefusedRecording, Stale, Applied, UndoRefused,
    ReferenceInvalid, ReferenceTooShort, RegionSilent,
    Error, Interrupted, InvalidProposal, NoAnalyzer, ApplyRefused,
};

// Two answers only (owner, 2026-12-15): a band is inside its limit or it is not.
enum class Verdict { None, Within, Beyond };

struct MeterRow {
    std::string name, range;       // "Presence", "1.2-3.5k Hz"
    std::string now, target, after;  // signed dB text; after is "-" before Analyse
    double now_db = 0.0, target_db = 0.0, after_db = 0.0;
    bool has_after = false, ceiling = false;
    Verdict verdict = Verdict::None;
    std::string verdict_word;
    std::string accessible;         // one name, read in full (section 6)
};

struct IndexRow {
    std::string name, value, limit;
    Verdict verdict = Verdict::None;
    std::string verdict_word;
};

struct LayerCardView {
    std::string name, band, notch, drive, send, width;
    std::string accessible;
};

struct CurvePoint {
    double hz = 0.0;                 // the point's centre on the log axis
    double now_db = 0.0, target_db = 0.0, after_db = 0.0, remaining_db = 0.0;
};

struct BusChoice {
    std::string id, name;
};

struct View {
    State state = State::IdleNoReference;
    std::string status;
    std::string approximate;   // shown on every result (section 8)
    std::string help;

    // Reference block.
    std::string reference_name;
    double length_s = 0.0, region_start_s = 0.0, region_end_s = 0.0;
    bool have_region = false, region_confirmed = false;
    std::string region_readout;
    // Source row.
    std::vector<BusChoice> buses;
    int bus_index = -1;
    std::string bus_text;      // the chosen bus's name, or "Choose a bus"

    // Enabled flags.
    bool can_choose_file = true, can_region = false, can_suggest = false, can_use_region = false;
    bool can_choose_bus = true, can_analyse = false, can_apply = false, can_undo = false;
    bool can_cancel_run = false;   // Cancel stops a run; otherwise it closes
    bool can_close = true;

    // Result.
    bool has_result = false, greyed = false, applied = false;
    // Tolerance (dB), chosen before Analyse; the result's own is the proposal's.
    double tolerance_db = 1.5;
    std::string tolerance_text;      // "1.5 dB"
    bool can_set_tolerance = true;
    bool within_tolerance = false;   // the contract's verdict on the result
    std::string tolerance_verdict;   // "Within tolerance" / "Outside tolerance: ... Apply is still available."
    std::string iterations_text;     // "37 iterations, stopped: within tolerance"
    bool will_render_track = false;  // the result carries a rendered match
    std::string apply_note;          // what Apply does not do (the bus stays unmuted)
    std::string analyse_label;
    int step = 0;
    int iteration = 0;            // while analysing: the closed-loop pass, 0 before the first
    bool has_residual = false;
    std::string residual;         // "1.2 dB", shown beside the iteration
    std::string stop_label;       // the Analyse button reads this while a run is going
    std::vector<MeterRow> meters;
    IndexRow mud, harsh;
    std::string eq_title;
    std::vector<std::string> eq_rows;
    std::string eq_empty;
    std::string layers_title;
    std::vector<LayerCardView> layers;
    std::string layers_empty;
    std::string summary;
    bool loudness_over = false, correlation_under = false;
    std::string over_word;
    std::vector<std::string> notes;
    // The band curve's text alternative: one line per region, "now, target, after".
    std::vector<std::string> curve_rows;
    // The plain spectrum view: reference (target), yours (now), the render
    // (after) and what is left (target minus after, the contract's residual).
    std::vector<CurvePoint> curve;
};

}  // namespace sonora::ui_guitar_rebuild
