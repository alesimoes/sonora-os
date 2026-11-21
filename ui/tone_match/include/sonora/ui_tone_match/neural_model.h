// SPDX-License-Identifier: GPL-3.0-or-later
//
// The neural Tone Match flow's state machine, without a window (spec section
// 8; ADR-0323/0324). It reads the reference, region and DI the chain flow's
// ToneMatchModel already holds, adds the mode, the dry file, the budget and
// the fit's progress and report, and view() returns what the window shows.
// Qt-free, so a test calls each transition and reads each string.
//
// Rules the model keeps for the operator:
// - The ceiling of a mode is shown before the fit; the badge is measured
//   after it and never better than the measurement (neural_features.h).
// - A change to the inputs a result was made from drops it: a result for
//   another reference or mode would be a control that lies.
// - Cancel writes nothing to the session. `Keep best so far` is offered only
//   when the cancelled fit's best model beat the baseline, and only pressing
//   it writes the model.
// - A refusal the operator must see is `held` until the state changes.
#pragma once

#include <optional>
#include <string>

#include "sonora/ui_tone_match/neural_features.h"
#include "sonora/ui_tone_match/neural_progress.h"
#include "sonora/ui_tone_match/neural_runner.h"
#include "sonora/ui_tone_match/neural_view.h"
#include "sonora/ui_tone_match/tone_match_model.h"
#include "sonora/ui_tone_match/tone_params.h"

namespace sonora::ui_tone_match {

struct NeuralConfig {
    bool gpu_available = true;      // a CUDA device was found
    bool preview_available = false;  // an A/B render path exists
    bool ml_separation = false;      // the ML stem model is installed (Mix)
    int free_slots = 0;
};

// What the plugin reports about the model it loaded (spec section 8).
enum class PluginStatus { Ok, ModelMissing, ModelDamaged, EcoInUse, NoVariantFits };

// The tone the Tone tab shows: a fit's result, or a saved tone opened.
struct ToneInfo {
    bool present = false;
    tonematch::ToneModelAsset asset;
    std::string name;
    TierKind tier = TierKind::NotReached;
    NeuralMode mode = NeuralMode::Isolated;
    bool nc = false;
    bool from_fit = false;  // carries the fit's scores, so edits grey them
};

class NeuralModel {
public:
    NeuralModel(const ToneMatchModel& base, NeuralConfig config);

    void set_free_slots(int n) { cfg_.free_slots = n < 0 ? 0 : n; }
    void set_gpu_available(bool gpu);
    void set_usable_base_models(int n) { base_models_ = n; }

    // --- mode and inputs ---
    // The operator's choice. Ignored while a fit runs.
    void set_mode(NeuralMode m);
    // The detector's choice, when there is one: only the tag.
    void set_detected(std::optional<NeuralMode> m) { detected_ = m; }
    // A dry file selects Paired capture by itself (plan 1.2 step 2).
    void set_dry(const std::string& path, double length_s);
    void clear_dry();
    // The alignment the analyzer found between reference and dry.
    void set_alignment(bool found, double offset_ms);
    void set_budget(Budget b);
    void set_good_enough(bool on) { if (!running_) good_enough_ = on; }

    // --- running ---
    bool inputs_ready() const;
    bool can_start() const;
    bool make_request(NeuralRequest& out, const std::string& session_dir) const;
    // `on_cpu`: the operator confirmed the CPU run (the GPU is missing).
    void begin_run(bool on_cpu);
    void on_progress(const NeuralProgress& p);
    void finish(const NeuralOutcome& o);
    bool running() const { return running_; }

    // --- the result ---
    bool has_report() const { return report_.has_value(); }
    const analyze::TonematchNeuralReport* report() const { return report_ ? &*report_ : nullptr; }
    // A cancelled fit whose best model beats the baseline.
    bool can_keep_best() const;
    const ToneInfo& tone() const { return tone_; }
    // The library's view of the tone (its card's name and licence).
    void set_tone_details(const std::string& name, bool nc);
    // Opens a saved tone in the Tone tab for preview; the plugin is untouched.
    void open_tone(const ToneInfo& info);

    // --- the Tone tab ---
    const ToneValues& values() const { return values_; }
    bool edit_value(const std::string& id, double value);
    void set_ab_source(int source);
    bool can_apply() const;
    void mark_applied();
    void mark_saved_preset(const std::string& name);
    void begin_reload();
    void end_reload() { reloading_ = false; }
    void set_plugin_status(PluginStatus s) { plugin_status_ = s; }

    NeuralView view();

private:
    void sync_inputs();
    void drop_result();
    void take_tone_from_report();
    bool capture_inputs_ready() const;
    NState state_now() const;
    NState result_state() const;
    NState input_state() const;
    std::string status_for(NState s) const;
    void fill_modes(NeuralView& v) const;
    void fill_progress(NeuralView& v) const;
    void fill_result(NeuralView& v);
    void fill_tone(NeuralView& v) const;
    NeuralEnabled enabled_for(NState s) const;
    float baseline_now() const;
    float neural_now() const;

    const ToneMatchModel& base_;
    NeuralConfig cfg_;
    int base_models_ = 0;
    NeuralMode mode_ = NeuralMode::Isolated;
    std::optional<NeuralMode> detected_;
    std::string dry_path_;
    double dry_length_ = 0.0;
    bool alignment_checked_ = false, alignment_found_ = false;
    double alignment_ms_ = 0.0;
    Budget budget_ = Budget::Fast;
    bool good_enough_ = true;
    std::string inputs_key_;

    bool running_ = false, on_cpu_ = false;
    NeuralProgress progress_;
    float seen_baseline_ = -1.0f, seen_neural_ = -1.0f;
    std::optional<NeuralOutcome> outcome_;
    std::optional<analyze::TonematchNeuralReport> report_;
    Judged judged_;

    ToneInfo tone_;
    ToneValues values_ = tone_defaults();
    bool edited_ = false;
    int ab_source_ = 1;
    bool applied_ = false, reloading_ = false;
    std::string saved_preset_;
    PluginStatus plugin_status_ = PluginStatus::Ok;
};

}  // namespace sonora::ui_tone_match
