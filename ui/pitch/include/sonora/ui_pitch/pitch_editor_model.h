// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Pitch editor's state (ADR-0360): the notes sung in one region, the
// operator's edit of each, and Apply, which turns them into one sample.edit
// "tune". Qt-free, so all of it is tested without a display; the panel only
// draws what this says and reports the operator's gestures back.
//
// The notes always describe the original take: the engine renders every Apply
// from it, so editing goes on after an Apply or an undo. Apply is refused,
// never guessed, and every refusal is also kept as the held notice, which
// stays until the operator dismisses it.
#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <utility>
#include <vector>

#include "sonora/pitch/analysis.h"
#include "sonora/pitch/plan.h"
#include "sonora/pitch/target_contour.h"
#include "sonora/ui_pitch/edit_note.h"
#include "sonora/ui_pitch/note_selection.h"
#include "sonora/ui_pitch/pitch_engine.h"

namespace sonora::ui_pitch {

enum class SnapMode { Off, Semitone, Scale };

// The inspector's dials, each in the unit the panel shows.
enum class NoteField {
    Centre,      // percent
    Drift,       // percent kept
    Vibrato,     // percent of the sung depth
    Transition,  // ms
    Formant,     // cents
    Gain,        // dB
    Rate,        // added vibrato, Hz
    Depth,       // added vibrato, cents
    Delay,       // added vibrato, ms
    Attack,      // added vibrato, ms
};

// The note's value of one dial.
double field_value(const api::TuneNote& n, NoteField field);

// The dial's name in the panel's signal: "centre", "drift", ...
bool note_field(const std::string& name, NoteField& out);

// Shifts past this are warned about (ADR-0360 section 4).
inline constexpr double kWarnShiftCents = 500.0;

// The region being edited.
struct PitchRegion {
    uint64_t id = 0;
    uint64_t position = 0;  // timeline frame of its first sample
    uint64_t length = 0;    // frames on the timeline
    uint32_t rate = 0;
    std::string name;
};

// target_contour(), injected so a test can stand in for it.
using TargetFn = std::function<bool(const pitch::VoiceAnalysis&, const api::TuneSpec&,
                                    pitch::TargetContour&, std::string&)>;

class PitchEditorModel {
public:
    explicit PitchEditorModel(PitchCommandSink* sink = nullptr);

    void set_sink(PitchCommandSink* sink) { sink_ = sink; }
    void set_target_fn(TargetFn fn) { target_fn_ = std::move(fn); }
    void set_capability(PitchCapability capability) { capability_ = std::move(capability); }
    const PitchCapability& capability() const { return capability_; }

    // A session opened or another region is edited: nothing of the last one's
    // notes, notice or pending Apply survives. The capability stays (it is the
    // connection's, not the session's).
    void reset_session();
    // The take is being analysed: nothing to edit yet, and it says so.
    void analysing(const PitchRegion& region);
    // The take could not be read or analysed; the reason is held.
    void fail(const std::string& why);

    // `saved` is the edit list of a tuned region (empty for a take). Refused
    // (held) when the analysis holds no note or one outside its audio.
    bool open(const PitchRegion& region, pitch::VoiceAnalysis analysis,
              const std::vector<api::TuneNote>& saved, std::string& why);
    bool is_open() const { return open_; }
    const PitchRegion& region() const { return region_; }
    const pitch::VoiceAnalysis& analysis() const { return analysis_; }

    std::size_t size() const { return notes_.size(); }
    const EditNote& note(std::size_t i) const { return notes_[i]; }
    bool edited() const;

    // The primary note of the selection, or -1.
    int selected() const { return selection_.primary(); }
    const NoteSelection& selection() const { return selection_; }
    bool is_selected(int index) const { return selection_.contains(index); }
    // That note alone. -1 clears; any other index outside the notes is refused.
    bool select(int index);
    bool toggle_selected(int index);   // Ctrl-click
    bool extend_selection(int index);  // Shift-click
    // `base` and these: a box dragged over the notes.
    void select_many(const std::vector<int>& indices, const NoteSelection& base);
    bool select_all(std::string& why);
    // The selected notes do not agree on this dial.
    bool mixed(NoteField field) const;
    std::size_t with_added_vibrato() const;  // of the selected

    // A vertical drag of note `index`, and of the whole selection when it is
    // part of one: the dragged note snaps as snap_mode() says and the others
    // move by the same amount, so the intervals stay.
    bool begin_drag(int index, std::string& why);
    bool drag_to(double delta_cents, std::string& why);
    void end_drag() {
        if (drag_index_ < 0) return;
        drag_index_ = -1;
        end_gesture();
    }
    bool dragging() const { return drag_index_ >= 0; }

    SnapMode snap_mode() const { return snap_mode_; }
    void set_snap_mode(SnapMode mode) { snap_mode_ = mode; }
    int key() const { return key_; }
    bool set_key(int key, std::string& why);
    pitch::Scale scale() const { return scale_; }
    void set_scale(pitch::Scale scale);
    // Where the key came from, for the key bar.
    const std::string& key_note() const { return key_note_; }
    double amount() const { return amount_; }
    bool set_amount(double percent, std::string& why);
    // Every note to the nearest degree of key() and scale(), by amount(), with
    // half of the drift kept and the vibrato as it is.
    bool correct_all(std::string& why);

    // Calls between these are one undo step: a turn of a dial.
    void begin_gesture();
    void end_gesture();
    bool can_undo_edit() const { return !history_.empty(); }
    bool undo_edit(std::string& why);
    // The steps undo_edit() took back, until another edit replaces them.
    bool can_redo_edit() const { return !redo_.empty(); }
    bool redo_edit(std::string& why);

    // Every selected note; split and join_next take exactly one.
    bool set_value(NoteField field, double value, std::string& why);
    bool nudge(int semitones, std::string& why);
    // On for every selected note that lacks it; off when all have it.
    bool toggle_added_vibrato(std::string& why);
    // Cuts the selected note at `frame` (its middle when outside it).
    bool split(std::size_t frame, std::string& why);
    bool join_next(std::string& why);
    // Every note back to as sung.
    bool reset_edits(std::string& why);

    // The edit list as it would be sent: the notes that change the sound.
    api::TuneSpec spec() const;
    // target_contour() of spec(); null when nothing is edited or it refused,
    // and then preview_problem() says why.
    const pitch::TargetContour* target() const;
    const std::string& preview_problem() const;

    // Sends sample.edit "tune" and waits for its reply (on_reply).
    bool apply(std::string& why);
    void on_reply(uint64_t seq, bool ok, const std::string& message);
    bool pending() const { return pending_seq_ != 0; }
    const std::string& last_argument() const { return last_argument_; }

    const std::string& notice() const { return notice_; }
    void dismiss_notice() { notice_.clear(); }
    const std::string& status() const { return status_; }

private:
    bool refuse(std::string& why, const std::string& text);
    bool editable(std::string& why);
    bool has_selection(std::string& why);
    bool one_selected(std::string& why);
    void close_gestures();
    void forget_history();
    void changed() { target_stale_ = true; }
    void choose_key(const pitch::KeyEstimate& estimate);
    void place(EditNote& n, double target_cents);
    double snapped(double cents) const;
    void retarget_unplaced();

    PitchCommandSink* sink_ = nullptr;
    TargetFn target_fn_;
    PitchCapability capability_;
    bool open_ = false;
    PitchRegion region_;
    pitch::VoiceAnalysis analysis_;
    std::vector<EditNote> notes_;
    NoteSelection selection_;
    int drag_index_ = -1;
    // Where each selected note sounded when the drag began.
    std::vector<std::pair<int, double>> drag_origins_;
    struct Step {
        std::vector<EditNote> notes;
        NoteSelection selection;
    };
    std::vector<Step> history_;
    std::vector<Step> redo_;
    Step before_;
    int gesture_depth_ = 0;
    SnapMode snap_mode_ = SnapMode::Scale;
    int key_ = 0;
    pitch::Scale scale_ = pitch::Scale::Chromatic;
    std::string key_note_;
    double amount_ = 100.0;
    mutable bool target_stale_ = true;
    mutable bool target_ok_ = false;
    mutable pitch::TargetContour target_;
    mutable std::string preview_problem_;
    uint64_t pending_seq_ = 0;
    std::string last_argument_;
    std::string notice_;
    std::string status_;
};

}  // namespace sonora::ui_pitch
