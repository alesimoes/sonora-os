// SPDX-License-Identifier: GPL-3.0-or-later
//
// Qt face of the Guitar Rebuild window (ADR-0379, docs/design/guitar-rebuild.md).
// Wraps RebuildModel (ui/guitar_rebuild): the QML reads `view` and calls the
// invokables; every decision, string and enabled flag is the model's. The
// analyser runs behind RebuildRunner and is polled from a timer on the
// interface thread; the reference file is read on a worker thread. None of
// them is the audio thread, and nothing here waits for it.
//
// Apply turns the proposal into model operations (AddBus, AddSend, AddInsert)
// off the audio thread and sends them as one mix.plan.apply on the session
// revision it was measured on: the engine applies them as one undo step and
// refuses a session that moved on. The model says "applied" only after the
// engine's Ok. Undo is offered only while that step is the last in the history.
//
// A refusal the operator must see is `notice`, held until dismissed or the
// state changes, never the shell's 2.5 s status line. Opening the window
// starts from a fresh model: nothing of a previous run or session stays.
#pragma once

#include <QObject>
#include <QString>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>
#include <cstdint>
#include <functional>
#include <future>
#include <memory>

#include "insert_controller.h"
#include "sonora/audio_import.h"
#include "sonora/ui_guitar_rebuild/rebuild_apply.h"
#include "sonora/ui_guitar_rebuild/rebuild_model.h"

class QQuickItem;

namespace sonora::ui {

class GuitarRebuildController : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantMap view READ view NOTIFY changed)
    Q_PROPERTY(QVariantMap labels READ labels CONSTANT)
    Q_PROPERTY(QString notice READ notice NOTIFY changed)
    Q_PROPERTY(QVariantList minPeaks READ minPeaks NOTIFY referenceChanged)
    Q_PROPERTY(QVariantList maxPeaks READ maxPeaks NOTIFY referenceChanged)

public:
    using RunnerFactory = std::function<std::unique_ptr<ui_guitar_rebuild::RebuildRunner>(std::string& why)>;

    struct Hooks {
        // Queues an Engine-domain command; its seq, or 0 when not sent.
        std::function<std::uint64_t(const std::string& command, const std::string& argument)> send;
        std::function<bool()> recording;
        // The History's depth, and the plain Undo of the session.
        std::function<std::size_t()> undo_depth;
        std::function<bool(std::string& why)> undo;
        // Reads a reference file; null: the real reader on a worker thread.
        std::function<ui_tone_match::ReferenceInfo(const std::string& path)> probe;
        // Reads the rendered file's header; null: probe_audio.
        std::function<bool(const std::string& path, sonora::AudioInfo& out, std::string& why)> probe_render;
        // Where the engine writes this session: the rendered file is read from it.
        std::function<std::string()> session_folder;
        // "pt" or "en"; empty: the system's.
        std::string language;
    };

    GuitarRebuildController(InsertController& inserts, Hooks hooks, RunnerFactory runner = {},
                            QObject* parent = nullptr);
    ~GuitarRebuildController() override;

    QVariantMap view() const { return view_; }
    QVariantMap labels() const { return labels_; }
    QString notice() const { return notice_; }
    QVariantList minPeaks() const { return min_peaks_; }
    QVariantList maxPeaks() const { return max_peaks_; }

    // A new window session; `strip` is the insert menu's strip (-1: none): a
    // bus opens with itself chosen, a track with the bus it plays into.
    Q_INVOKABLE void open(int strip);
    Q_INVOKABLE void loadReference(const QString& path);
    Q_INVOKABLE void suggest();
    Q_INVOKABLE void useRegion();
    Q_INVOKABLE void dragStart(double seconds);
    Q_INVOKABLE void dragEnd(double seconds);
    Q_INVOKABLE void setBus(int index);
    Q_INVOKABLE void setTolerance(double db);
    Q_INVOKABLE void analyse();
    Q_INVOKABLE void stop();
    Q_INVOKABLE void apply();
    Q_INVOKABLE void undo();
    Q_INVOKABLE void dismissNotice();

    // The engine's answer to the mix.plan.apply this window sent.
    void onApplyReply(std::uint64_t seq, bool ok, const std::string& message);

    // Tests: runs the timer's work now.
    void pollNow() { poll(); }
    bool probing() const { return probe_.valid(); }
    ui_guitar_rebuild::RebuildModel& model() { return *model_; }

signals:
    void changed();
    void referenceChanged();

private:
    void poll();
    void refresh();
    void set_notice(const std::string& text);
    void accept_reference(ui_tone_match::ReferenceInfo info);
    bool guitar_bus(std::size_t choice, ui_guitar_rebuild::GuitarBus& out) const;
    bool fill_bus_facts(ui_guitar_rebuild::GuitarBus& out) const;
    bool read_render(ui_guitar_rebuild::GuitarBus& out) const;
    ui_guitar_rebuild::Config make_config(int strip);
    ui_guitar_rebuild::Lang lang() const;

    InsertController& inserts_;
    Hooks hooks_;
    RunnerFactory runner_factory_;
    std::unique_ptr<ui_guitar_rebuild::RebuildModel> model_;
    std::unique_ptr<ui_guitar_rebuild::RebuildRunner> runner_;
    std::vector<int> bus_strips_;   // the choice list's strip indices
    std::future<ui_tone_match::ReferenceInfo> probe_;
    QTimer timer_;
    QString notice_;
    QVariantMap view_, labels_;
    QVariantList min_peaks_, max_peaks_;
    // An Apply sent and not yet answered: its seq and the history depth before it.
    std::uint64_t pending_seq_ = 0;
    std::size_t depth_before_ = 0;
    bool notice_from_state_ = false;   // a state's own refusal goes when the state does
    bool open_ = false;
};

// Sets the window's `guitarRebuild` property; the caller keeps the result alive.
std::unique_ptr<GuitarRebuildController> attach_guitar_rebuild(QQuickItem* root, InsertController& inserts,
                                                              GuitarRebuildController::Hooks hooks,
                                                              GuitarRebuildController::RunnerFactory runner = {});

}  // namespace sonora::ui
