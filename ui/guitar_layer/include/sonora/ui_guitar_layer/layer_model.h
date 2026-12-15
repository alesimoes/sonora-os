// SPDX-License-Identifier: GPL-3.0-or-later
//
// The AS Guitar Layer window's state (ADR-0381, docs/design/guitar-layer.md):
// the document under review, the selection, every edit of a note (mute,
// delete, semitone shift, start and end) and every shape setting. Edits stay
// here until Render: the engine holds no per-note state. Qt-free; the
// controller in ui/qt shows what this says and calls it. Not the audio thread.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "sonora/api/guitar_layer.h"
#include "sonora/ui_guitar_layer/layer_runner.h"

namespace sonora::ui_guitar_layer {

enum class State { Empty, Analyzing, Reviewed, NoNotes, Rendering, Placing, Rendered, Failed };
const char* state_name(State s);   // "empty", "analyzing", ...

enum class Setting { Level, LowCut, Presence, Air, Pluck, Decay, Threshold, FizzTolerance };

// The window's keys (design §5).
enum class Key { Mute, Delete, Up, Down, SelectAll, Escape };

class LayerModel {
public:
    LayerModel(std::string strip_id, std::string strip_name);

    State state() const { return state_; }
    const api::LayerAnalysis& document() const { return doc_; }
    const std::vector<bool>& selected() const { return selected_; }
    // A message the user must see, held until dismissed or the state moves.
    const std::string& notice() const { return notice_; }
    void dismiss_notice() { notice_.clear(); }
    // "24 notes, 21 sounding, 3 muted".
    std::string status() const;

    bool can_analyze() const;
    bool can_render() const;
    bool busy() const;

    // --- runs ---------------------------------------------------------------
    AnalyzeRequest analyze_request() const;
    void begin_analyze();
    bool make_render_request(RenderRequest& out) const;
    void begin_render();
    // An analysis answer, or a render's: a render's document must carry the
    // render's names, and goes on to Placing.
    void finish(const LayerOutcome& o);
    // A sidecar found for this strip: reviewed (and rendered) as it was saved.
    bool open_sidecar(const std::string& json, std::string& why);

    // --- placing the render (mix.plan.apply) ----------------------------------
    void on_placed();
    void on_place_failed(const std::string& why);
    // The placing step was undone: the track and bus are gone, the file stays.
    void on_undone();
    // A refusal from outside the model (an undo that is no longer the last step).
    void say(const std::string& notice) { notice_ = notice; }

    // --- edits ----------------------------------------------------------------
    void select(std::size_t i, bool extend);
    void select_all();
    void clear_selection();
    void toggle_mute();
    void delete_selected();
    bool shift_selected(int semitones);
    // A dragged edge, in frames; clamped to the audio and the neighbours,
    // never shorter than 10 ms. False when `i` is not a note.
    bool set_span(std::size_t i, std::int64_t start, std::int64_t end);
    // Clamped to the contract's range. The threshold re-mutes every note the
    // user did not edit.
    void set(Setting s, double value);
    double get(Setting s) const;
    void set_reference(const std::string& path);
    // True when the key did something.
    bool key(Key k);

private:
    bool editable() const;
    void edited();

    std::string strip_id_, strip_name_;
    State state_ = State::Empty;
    api::LayerAnalysis doc_;
    std::vector<bool> selected_;
    std::string notice_;
};

}  // namespace sonora::ui_guitar_layer
