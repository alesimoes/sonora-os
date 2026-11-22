// SPDX-License-Identifier: GPL-3.0-or-later
//
// What the neural Tone Match flow shows, as plain data (docs/design/
// tone-match-neural.md, ADR-0323/0324). The window draws it and decides
// nothing: every string is computed in the model and checked by a test, so
// the QML stays a drawing. The tier and verdict words are the measurement's,
// never a better one.
#pragma once

#include <string>
#include <vector>

#include "sonora/ui_tone_match/tone_match_view.h"

namespace sonora::ui_tone_match {

enum class NeuralMode { Capture, Isolated, Mix };
enum class Budget { Fast, Best };
// The four phases of a fit (spec 4.1), in order.
enum class Phase { Baseline, WarmStart, Fitting, Verifying };

// The tier a result reached. Exact > Matched > Approximate > NotReached.
enum class TierKind { Exact, Matched, Approximate, NotReached };

// Spec section 8. Input states (no reference yet, no region...) are the chain
// flow's own and come through `base_state`; these are the ones the neural
// flow adds. None = the status line is the base state's.
enum class NState {
    None,
    NoBaseModel,
    NoModelFitted,
    DryMissing,
    NoAlignment,
    GpuUnavailable,
    Fitting,
    GoodEnough,
    BudgetReached,
    Cancelled,
    Interrupted,
    Failed,
    NotReached,
    KeptNeural,
    KeptChain,
    ModelMissing,
    ModelDamaged,
    EcoInUse,
    NoVariantFits,
    EditedAfterFit,
    Applied,
    SavedAsPreset,
    Reloading,
};

const char* nstate_name(NState s) noexcept;

struct ModeSegment {
    std::string key;       // capture / isolated / mix
    std::string title;     // "Paired capture"
    std::string subtitle;  // "Up to Exact capture"
    bool selected = false;
    bool detected = false;  // carries the "Detected" tag
    std::string tooltip;
};

struct BadgeView {
    TierKind tier = TierKind::NotReached;
    std::string key;   // exact / matched / approximate / not_reached
    std::string text;  // "EXACT CAPTURE"
};

struct FeatureRowView {
    std::string name;      // "Harmonics H2 to H7"
    std::string residual;  // "Residual 0.8 dB / gate 1.0 dB"
    std::string chip;      // WITHIN / CLOSE / BEYOND
    Tone tone = Tone::None;
    std::string reason;    // the analyzer's, verbatim; empty when WITHIN
};

struct PhaseView {
    std::string label;  // "Baseline"
    std::string key;    // baseline / warm_start / fitting / verifying
    std::string state;  // done / current / pending
};

struct ScoreCardView {
    std::string title;  // "Native chain" / "Neural model"
    std::string score;  // "2.31", empty while unknown
    double fill = 0.0;  // 0..1 of the bar
    std::string note;   // "baseline" / "beats baseline" / "Not yet better than the baseline"
};

struct NeuralEnabled {
    bool mode = false;
    bool dry_zone = false;
    bool budget = false;
    bool best_budget = false;
    bool good_enough = false;
    bool match = false;
    bool start_on_cpu = false;
    bool native_only = false;
    bool cancel = false;  // the window's Cancel (close) when nothing runs
    bool stop = false;    // Cancel while a fit runs
    bool keep_best = false;
    bool apply = false;
    bool ab = false;
    bool save_preset = false;
    bool native_instead = false;
    bool model_choice = false;
};

struct NeuralView {
    NState state = NState::None;
    State base_state = State::Empty;  // the chain flow's input state, for the status
    std::string status;               // empty: the base status stands
    bool held = false;

    // mode
    NeuralMode mode = NeuralMode::Isolated;
    std::vector<ModeSegment> modes;
    std::string ceiling_sentence;
    std::string expected_line;  // "Expected: up to Matched. Measured after the fit, not promised."
    bool show_dry = false;
    std::string dry_text;       // "No dry file" / "name.wav (20.0 s)"
    std::string dry_hint;       // "Paired capture needs the dry of the same take. ..."
    std::string alignment_text;  // "Aligned: offset +12.4 ms"
    bool alignment_caution = false;
    bool show_di = false;       // Isolated and Mix: the DI row
    std::string separation_line;  // "Separation is HPSS (local): Approximate at best."

    // budget
    Budget budget = Budget::Fast;
    std::string budget_text;      // "Fast: about 10 min on GPU, 45 min on CPU."
    std::string best_tooltip;     // "Best needs a GPU (about 30 min)." when off
    bool good_enough = true;
    bool confirm_cpu = false;     // the pre-start "No GPU found" row

    // progress
    bool show_progress = false;
    std::vector<PhaseView> phases;
    std::string phase_text;   // "Fitting to the reference"
    double progress = 0.0;    // 0..1
    std::string count_text;   // "Step 1240 / 3000"
    std::string eta_text;     // "about 6 min left" / "under a minute left" / "estimating"
    std::string best_esr_text;  // "Best ESR so far 0.034", capture only
    ScoreCardView baseline_card, neural_card;
    std::string never_worse = "Never worse than the baseline: the lower score is kept.";

    // result
    bool show_result = false;
    BadgeView badge;
    std::string kept_text;  // "Kept: neural model"
    std::vector<FeatureRowView> features;
    int below_approximate = 0;

    // tone tab
    std::string tone_name;
    bool nc_tag = false;
    std::string nc_tooltip;
    bool edited_dots = false;
    std::string tone_status;  // the Tone tab's own line: "No model fitted yet: ..."
    std::string ab_note;  // why the A/B is off
    int ab_source = 1;    // 0 reference, 1 model, 2 native chain
    std::string plugin_warning;  // a held banner: model missing / damaged / no variant fits
    std::string plugin_info;     // eco in use

    NeuralEnabled enabled;
};

// --- the libraries (spec 5) ---

struct BaseModelRow {
    std::string name;
    std::string architecture;  // Full / Eco
    std::string trained_on;
    bool nc = false;
    bool damaged = false;      // "Damaged - not used"
    std::string id;
};

struct ToneRow {
    std::string sha256;
    std::string name;
    std::string mode_text;   // Capture / Isolated / Mix
    NeuralMode mode = NeuralMode::Isolated;
    BadgeView badge;
    std::string date;        // ISO
    bool nc = false;
    bool damaged = false;
};

struct LibraryView {
    std::vector<BaseModelRow> base_models;
    std::vector<ToneRow> tones;     // this session's
    std::vector<ToneRow> presets;   // the user library
    std::string base_empty = "No base model installed. Isolated stem and Mix need one. Paired capture needs one for its warm start.";
    std::string tones_empty = "No tones saved in this session. Save a fit to keep it with the session.";
    std::string presets_empty = "No presets yet. Save a tone as a preset from the Tone tab.";
    std::string delete_text = "Delete this tone? Plugins that use it are bypassed; the take is not affected.";
};

}  // namespace sonora::ui_tone_match
