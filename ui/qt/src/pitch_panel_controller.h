// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Edit window's way into the Pitch editor (ADR-0360). Owns the one
// PitchEditorModel, takes the selected region's audio from the session, has it
// analysed off the interface's thread, builds the panel from kPitchPanelUrl's
// text over the window and turns the panel's gestures into model calls. The
// audio thread is never involved: analysis is the interface's, the render is
// the engine's.
//
// The entry is offered only while canOpen(): the engine advertises pitch.tune
// and a pitched region is selected. A refusal after that is the panel's held
// notice, never a status line, and never a panel that looks empty without
// saying why.
#pragma once

#include <QObject>
#include <QPointer>
#include <QQuickItem>
#include <QVariantList>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "pitch_align_sources.h"
#include "sonora/ui_pitch/pitch_editor_model.h"
#include "sonora/ui_pitch/pitch_engine.h"
#include "sonora/ui_pitch/pitch_view.h"

namespace sonora::ui {

// What the session hands over for the selected region.
struct PitchCapture {
    ui_pitch::PitchRegion region;
    std::vector<float> mono;           // the audio to analyse: the original take
    std::vector<api::TuneNote> saved;  // the edit list of a tuned region
    bool tuned = false;
    pitch::AnalysisConfig config;      // carries the session key
    // Set when the audio is still to be read: fills `mono` and region.rate,
    // off the interface's thread, so it holds copies and no session object.
    std::function<bool(PitchCapture&, std::string& why)> load;
};

// A region longer than this (10 s at 48 kHz) is judged pitched or not off the
// interface's thread; a shorter one at once, so its menu entry is right the
// first time it is shown.
inline constexpr uint64_t kInlineVerdictFrames = 480000;

// What the panel's listening buttons and badge need from the window. Any may
// be unset: the control is then not shown or does nothing.
struct PitchHost {
    std::function<void(uint64_t frame)> play;  // from this timeline frame
    std::function<void()> stop;
    std::function<void()> undo;
    std::function<std::string()> undo_text;
    std::function<bool()> can_undo;
    std::function<bool(uint64_t region)> tuned;  // the region plays a tuned copy
    // What this region's notes can be aligned to, and the beats drawn behind
    // them, in frames from its start (ADR-0398).
    std::function<std::vector<AlignChoice>(const ui_pitch::PitchRegion&)> align;
    std::function<std::vector<uint64_t>(const ui_pitch::PitchRegion&)> beats;
    // Plays a rendered phrase on its own, before Apply.
    std::function<bool(const std::vector<float>& mono, uint32_t rate, std::string& why)> listen;
    std::function<void()> hush;  // stops that phrase, and only it
};

// What the per-track entries (the insert menu, the region menu, the "Pitch"
// marker) need to know about the session. Unset, none of them is offered.
struct PitchTracks {
    std::function<bool(int track)> audio;
    std::function<int()> region_track;         // of the selected region; -1: none
    std::function<std::vector<int>()> tuned;   // tracks holding pitch edits
    std::function<bool(int track)> select_tuned;  // selects the edited region
    // The region the editor acts on instead of the selected one; 0: none.
    std::function<void(uint64_t region)> aim;
    std::function<void()> open;                // the editor, over the window
    std::function<void(const std::string&)> notice;  // held, not the status line
};

class PitchPanelController : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList tunedTracks READ tunedTracks NOTIFY tunedTracksChanged)

public:
    // False with `why` when there is no region or its audio cannot be read.
    using Capture = std::function<bool(PitchCapture&, std::string& why)>;
    using Capability = std::function<ui_pitch::PitchCapability()>;
    using Analyser = std::function<bool(const std::vector<float>&, uint32_t,
                                        const pitch::AnalysisConfig&, pitch::VoiceAnalysis&,
                                        std::string&)>;
    // Runs `work`, then `done` on the interface's thread. The default runs
    // both at once; the window's runs `work` on a thread of its own.
    using Runner = std::function<void(std::function<void()> work, std::function<void()> done)>;

    PitchPanelController(Capture capture, Capability capability, QObject* parent = nullptr);
    ~PitchPanelController() override;

    void setAnalyser(Analyser analyser) { analyser_ = std::move(analyser); }
    void setRunner(Runner runner) { runner_ = std::move(runner); }
    void setHost(PitchHost host) { host_ = std::move(host); }

    // The engine's own Hello read; unset says "not advertised", never "maybe".
    Q_INVOKABLE bool available() const;
    Q_INVOKABLE QString reason() const;
    // A region is selected (cheap: no audio is read).
    void setHasRegion(std::function<bool()> f) { has_region_ = std::move(f); }
    Q_INVOKABLE bool hasRegion() const { return has_region_ && has_region_(); }
    // Identity of the selected region's audio (id, position, length, source),
    // so the pitched verdict is analysed once per region and again after an
    // edit changes it. Unset, every question analyses afresh.
    void setRegionKey(std::function<uint64_t()> f) { region_key_ = std::move(f); }
    // False only when the region's audio was read and analysed and is
    // unpitched or polyphonic: `pitchReason()` says which. A region whose
    // audio cannot be read, or a long one still being judged, stays offered,
    // and the panel holds the refusal.
    Q_INVOKABLE bool pitchedRegion() const;
    Q_INVOKABLE QString pitchReason() const;
    // The menu item's enabled state: available, a region selected, pitched.
    Q_INVOKABLE bool canOpen() const { return available() && hasRegion() && pitchedRegion(); }
    // The tooltip of the disabled item: the first thing that is wrong.
    Q_INVOKABLE QString disabledReason() const;

    // The per-track entries (pitch_panel_tracks.cpp).
    void setTracks(PitchTracks tracks) { tracks_ = std::move(tracks); }
    // Whether the track has a pitch entry at all: an audio track, on an engine
    // that can save a tune.
    Q_INVOKABLE bool offeredFor(int track) const;
    // Why the track's entry is greyed; empty when it opens. It acts on the
    // selected region of that track only.
    Q_INVOKABLE QString disabledReasonFor(int track) const;
    // The "Pitch" marker's click: the editor on the track's edited region.
    Q_INVOKABLE void reopen(int track);
    // While the region menu is up: the region under the pointer, by decimal
    // id, so the selection the operator made is not touched. "" ends it.
    Q_INVOKABLE void aimAt(const QString& region);
    QVariantList tunedTracks() const { return tuned_tracks_; }
    void refreshTunedTracks();

    // Where Apply goes; unset, Apply is refused by the model, loudly.
    void setSink(ui_pitch::PitchCommandSink* sink) { model_.set_sink(sink); }
    void setSink(std::unique_ptr<ui_pitch::PitchCommandSink> sink) {
        owned_sink_ = std::move(sink);
        model_.set_sink(owned_sink_.get());
    }
    // The engine's answer to the render Apply sent (seq as the sink returned
    // it). Unknown seqs are the model's to ignore.
    void applyReply(uint64_t seq, bool ok, const std::string& message);
    // The link to the engine is down: a render on its way will not answer.
    void engineLost();
    // The engine would not play the phrase; held like every refusal.
    void listenRefused(const std::string& why);

    // Builds and shows the panel over `parent`. False when it is not offered
    // (nothing is shown); an analysis refusal still shows, with its notice.
    Q_INVOKABLE bool open(QQuickItem* parent);
    QQuickItem* panel() const { return panel_; }
    ui_pitch::PitchEditorModel& model() { return model_; }

    // A key's command while the panel is up: Select All takes every note,
    // Undo and Redo the note edits. False leaves it to the window (Undo with
    // no note edit left undoes the session's last step, the Apply, and Redo
    // brings it back).
    bool claimCommand(const std::string& command);

    // Another session: the editor closes and forgets the last one.
    void sessionOpened();
    // Draws the model again (the session's history or the badge changed).
    void refresh();

signals:
    void tunedTracksChanged();

private slots:
    void onPressed(qreal x, qreal y, int modifiers);
    void onDragged(qreal dx, qreal dy);
    void onReleased();
    void onValue(const QString& field, qreal value);
    void onGestureBegan();
    void onGestureEnded();
    void onSelectAll();
    void onUndoEdit();
    void onAddVibrato();
    void onNudge(int semitones);
    void onSplit();
    void onJoin();
    void onSnapMode(int mode);
    void onKey(int key);
    void onScale(int scale);
    void onAmount(qreal percent);
    void onCorrect();
    void onZoom(int steps);
    void onShowAll();
    void onScrolled(qreal fraction);
    void onPlay();
    void onStop();
    void onUndo();
    void onApply();
    void onReset();
    void onNoticeDismissed();
    void onClosed();
    // The timing row and the audition (pitch_panel_timing.cpp).
    void onAlignChosen(int index);
    void onAlign();
    void onProposalToggled(int note);
    void onAcceptTiming();
    void onDropProposals();
    void onTimingAmount(qreal percent);
    void onListen(bool sung);
    void onFoundKey();
    void onRedoEdit();

private:
    struct Job;
    bool build(QQuickItem* parent);
    void connectPanel();
    void connectTiming();
    void readAlignChoices();
    void showTiming();
    void analyse(PitchCapture capture);
    void analysed(Job& job, uint64_t generation);
    ui_pitch::PitchViewport viewport() const;
    // Runs a model edit, keeps its refusal on screen and redraws.
    void edit(const std::function<bool(std::string&)>& change);
    void redoEdit();
    // Forgets the box or click in flight: its note indices may be stale.
    void dropPress();

    Capture capture_;
    Capability capability_;
    Analyser analyser_;
    Runner runner_;
    PitchHost host_;
    PitchTracks tracks_;
    QVariantList tuned_tracks_;
    std::function<bool()> has_region_;
    std::function<uint64_t()> region_key_;
    struct Verdict {
        bool known = false;
        uint64_t key = 0;
        bool pitched = true;
        std::string reason;
        uint64_t ticket = 0;  // the judgement this verdict waits for
    };
    const Verdict& verdict() const;
    mutable uint64_t tickets_ = 0;
    mutable Verdict verdict_;
    std::unique_ptr<ui_pitch::PitchCommandSink> owned_sink_;
    ui_pitch::PitchEditorModel model_;
    ui_pitch::TimeWindow time_;
    QPointer<QQuickItem> panel_;
    ui_pitch::PitchViewport drag_view_;  // the roll as it was when the drag began
    bool drag_moved_ = false;
    // A press goes up and down or sideways, whichever it did first.
    enum class DragAxis { None, Pitch, Time };
    DragAxis drag_axis_ = DragAxis::None;
    ui_pitch::NotePart drag_part_ = ui_pitch::NotePart::Body;
    qreal press_x_ = 0.0, press_y_ = 0.0;
    int collapse_to_ = -1;  // a click on one of several selects it alone
    bool boxing_ = false;   // dragging a box from empty roll
    ui_pitch::NoteSelection box_base_;
    std::size_t split_frame_ = 0;  // where the roll was last pressed
    bool tuned_ = false;
    std::vector<AlignChoice> aligns_;
    int align_index_ = 0;
    std::vector<uint64_t> beats_;
    std::shared_ptr<const std::vector<float>> mono_;  // the analysed take, to listen to
    uint64_t listen_ticket_ = 0;
    uint64_t generation_ = 0;  // an analysis of an earlier opening is dropped
    std::string refusal_;      // a capture refusal, shown until dismissed
};

}  // namespace sonora::ui
