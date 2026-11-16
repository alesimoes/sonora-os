// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Edit window's way into the Note Pitch panel (time.pitch, ADR-0143).
// Owns the one PitchEditorModel, captures the selected region's audio on the
// interface thread, analyses it, builds the panel from kPitchPanelUrl's text
// over the window and turns the panel's gestures into model calls. The audio
// thread is never involved: analysis is the interface's, the render is the
// engine's.
//
// The entry is offered only while canOpen(): the engine advertises pitch edit
// (the Hello read the edit-pitch-off scene shows) and a pitched region is
// selected. A refusal after that is the panel's held notice, never a status
// line, and never a panel that looks empty without saying why.
#pragma once

#include <QObject>
#include <QPointer>
#include <QQuickItem>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "sonora/ui_pitch/pitch_editor_model.h"
#include "sonora/ui_pitch/pitch_engine.h"
#include "sonora/ui_pitch/pitch_view.h"

namespace sonora::ui {

// What the session hands over for the selected region: its identity and its
// audio mixed down to mono, for the tracker.
struct PitchCapture {
    ui_pitch::PitchRegion region;
    std::vector<float> mono;
};

class PitchPanelController : public QObject {
    Q_OBJECT

public:
    // False with `why` when there is no region or its audio cannot be read.
    using Capture = std::function<bool(PitchCapture&, std::string& why)>;
    using Capability = std::function<ui_pitch::PitchCapability()>;

    PitchPanelController(Capture capture, Capability capability, QObject* parent = nullptr);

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
    // audio cannot be read stays offered, and the panel holds that refusal.
    Q_INVOKABLE bool pitchedRegion() const;
    Q_INVOKABLE QString pitchReason() const;
    // The menu item's enabled state: available, a region selected, pitched.
    Q_INVOKABLE bool canOpen() const { return available() && hasRegion() && pitchedRegion(); }
    // The tooltip of the disabled item: the first thing that is wrong.
    Q_INVOKABLE QString disabledReason() const;

    // Where Apply goes; unset, Apply is refused by the model, loudly.
    void setSink(ui_pitch::PitchCommandSink* sink) { model_.set_sink(sink); }
    void setSink(std::unique_ptr<ui_pitch::PitchCommandSink> sink) {
        owned_sink_ = std::move(sink);
        model_.set_sink(owned_sink_.get());
    }
    // The engine's answer to the render Apply sent (seq as the sink returned
    // it). Unknown seqs are the model's to ignore.
    void applyReply(uint64_t seq, bool ok, const std::string& message);

    // Builds and shows the panel over `parent`. False when it is not offered
    // (nothing is shown); an analysis refusal still shows, with its notice.
    Q_INVOKABLE bool open(QQuickItem* parent);
    QQuickItem* panel() const { return panel_; }
    ui_pitch::PitchEditorModel& model() { return model_; }

private slots:
    void onPressed(qreal x, qreal y);
    void onDragged(qreal dy);
    void onReleased();
    void onStraighten(qreal percent);
    void onVibrato(qreal percent);
    void onFormant(int cents);
    void onGain(qreal db);
    void onSnapMode(int mode);
    void onKey(int key);
    void onScale(int scale);
    void onAmount(qreal percent);
    void onSnapNotes();
    void onApply();
    void onReset();
    void onNoticeDismissed();
    void onClosed();

private:
    bool build(QQuickItem* parent);
    void connectPanel();
    void refresh();
    void held(const std::string& why);  // a refusal the operator must see

    Capture capture_;
    Capability capability_;
    std::function<bool()> has_region_;
    std::function<uint64_t()> region_key_;
    struct Verdict {
        bool known = false;
        uint64_t key = 0;
        bool pitched = true;
        std::string reason;
    };
    const Verdict& verdict() const;
    mutable Verdict verdict_;
    std::unique_ptr<ui_pitch::PitchCommandSink> owned_sink_;
    ui_pitch::PitchEditorModel model_;
    QPointer<QQuickItem> panel_;
    ui_pitch::PitchViewport drag_view_;  // the roll as it was when the drag began
    std::string refusal_;                // a capture refusal, shown until dismissed
};

}  // namespace sonora::ui
