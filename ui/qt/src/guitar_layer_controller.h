// SPDX-License-Identifier: GPL-3.0-or-later
//
// Qt face of the AS Guitar Layer window (ADR-0381, docs/design/guitar-layer.md).
// Wraps LayerModel (ui/guitar_layer): the QML reads `view` and `notes` and
// calls the invokables; every decision and string is the model's. The
// analyser runs behind LayerRunner, polled from a timer on the interface
// thread; nothing here is the audio thread or waits for it.
//
// Render: the runner writes the layer and its sidecar under the session's
// Audio Files/, the controller reads the file's header, builds the members
// (model::layer_track_ops) and sends one mix.plan.apply on the current
// revision: one undo step. "Placed" only after the engine's Ok; Undo only
// while that step is the last in the history.
//
// A refusal the operator must see is the model's held notice, never the
// shell's 2.5 s status line. Opening the window starts from a fresh model, or
// from the strip's sidecar when one is there.
#pragma once

#include <QObject>
#include <QString>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>
#include <cstdint>
#include <functional>
#include <memory>

#include "insert_controller.h"
#include "sonora/audio_import.h"
#include "sonora/ui_guitar_layer/layer_model.h"
#include "sonora/ui_guitar_layer/layer_runner.h"

class QQuickItem;

namespace sonora::ui {

class GuitarLayerController : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantMap view READ view NOTIFY changed)
    Q_PROPERTY(QVariantList notes READ notes NOTIFY changed)

public:
    using RunnerFactory = std::function<std::unique_ptr<ui_guitar_layer::LayerRunner>(std::string& why)>;

    struct Hooks {
        // Queues an Engine-domain command; its seq, or 0 when not sent.
        std::function<std::uint64_t(const std::string& command, const std::string& argument)> send;
        std::function<bool()> recording;
        std::function<std::size_t()> undo_depth;
        std::function<bool(std::string& why)> undo;
        // Reads the rendered file's header; null: probe_audio.
        std::function<bool(const std::string& path, sonora::AudioInfo& out, std::string& why)> probe_render;
        // Reads a sidecar; null: the file system. False when there is none.
        std::function<bool(const std::string& path, std::string& out)> read_text;
        std::function<std::string()> session_folder;
    };

    GuitarLayerController(InsertController& inserts, Hooks hooks, RunnerFactory runner = {},
                          QObject* parent = nullptr);
    ~GuitarLayerController() override;

    QVariantMap view() const { return view_; }
    QVariantList notes() const { return notes_; }

    // A new window session on mixer strip `strip` (a track or a bus).
    Q_INVOKABLE void open(int strip);
    Q_INVOKABLE void analyze();
    Q_INVOKABLE void stop();
    Q_INVOKABLE void render();
    Q_INVOKABLE void undo();
    Q_INVOKABLE void dismissNotice();
    Q_INVOKABLE void select(int index, bool extend);
    Q_INVOKABLE void selectAll();
    Q_INVOKABLE void clearSelection();
    Q_INVOKABLE void toggleMute();
    Q_INVOKABLE void deleteSelected();
    Q_INVOKABLE void shift(int semitones);
    Q_INVOKABLE void setSpan(int index, double start_s, double end_s);
    // "level", "lowCut", "presence", "air", "pluck", "decay", "threshold", "fizzTolerance".
    Q_INVOKABLE void setSetting(const QString& name, double value);
    Q_INVOKABLE void setReference(const QString& path);
    // "mute", "delete", "up", "down", "selectAll", "escape": true when it acted.
    Q_INVOKABLE bool key(const QString& name);

    // The engine's answer to the mix.plan.apply this window sent.
    void onApplyReply(std::uint64_t seq, bool ok, const std::string& message);

    // Tests: runs the timer's work now.
    void pollNow() { poll(); }
    ui_guitar_layer::LayerModel& model() { return *model_; }

signals:
    void changed();

private:
    void poll();
    void refresh();
    void place();
    void start_runner(bool render);
    bool strip_output(model::Id id, model::Id& out) const;

    InsertController& inserts_;
    Hooks hooks_;
    RunnerFactory runner_factory_;
    std::unique_ptr<ui_guitar_layer::LayerModel> model_;
    std::unique_ptr<ui_guitar_layer::LayerRunner> runner_;
    model::Id strip_id_ = 0;
    QTimer timer_;
    QVariantMap view_;
    QVariantList notes_;
    std::uint64_t pending_seq_ = 0;
    std::size_t depth_before_ = 0;
    bool placed_ = false;
};

// Sets the window's `guitarLayer` property; the caller keeps the result alive.
std::unique_ptr<GuitarLayerController> attach_guitar_layer(QQuickItem* root, InsertController& inserts,
                                                           GuitarLayerController::Hooks hooks,
                                                           GuitarLayerController::RunnerFactory runner = {});

}  // namespace sonora::ui
