// SPDX-License-Identifier: GPL-3.0-or-later
//
// Qt face of the Tone Match Drum flow (docs/design/tone-match-drum.md,
// ADR-0325/0326): the class, the run of `sonora-analyze tonematch-drum`, its
// hit strips, meters and native chain, and Apply as one undo step. Wraps
// DrumModel (ui/tone_match); the QML reads `view` and calls the invokables,
// every decision and string is the model's. The analyzer runs as a separate
// process through DrumRunner, polled from a timer on the interface thread:
// never the audio thread, and nothing here waits for it.
//
// The reference, region and the owner's track are the chain flow's:
// ToneMatchController owns them and binds this object to its model whenever a
// window session opens. `active` is whether the operator chose Kick or Snare;
// while it is off the window is the guitar's and this object does nothing.
// Cancel kills the child and writes nothing; only `apply` puts a chain on the
// strip. A refusal the operator must see is `notice`, held until dismissed.
#pragma once

#include <QObject>
#include <QSet>
#include <QString>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "insert_controller.h"
#include "sonora/ui_tone_match/drum_model.h"

namespace sonora::ui {

class ToneMatchDrumController : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantMap view READ view NOTIFY changed)
    Q_PROPERTY(QVariantList sections READ sections NOTIFY changed)
    Q_PROPERTY(QVariantMap panelValues READ panelValues NOTIFY changed)
    Q_PROPERTY(int selectedStep READ selectedStep NOTIFY changed)
    Q_PROPERTY(int layoutRevision READ layoutRevision NOTIFY layoutChanged)
    Q_PROPERTY(QString notice READ notice NOTIFY changed)
    Q_PROPERTY(int appliedSlot READ appliedSlot NOTIFY changed)
    Q_PROPERTY(bool running READ running NOTIFY changed)
    Q_PROPERTY(bool active READ active NOTIFY changed)

public:
    using RunnerFactory = std::function<std::unique_ptr<ui_tone_match::DrumRunner>(std::string& why)>;

    // `factory` null: the production runner (sonora-analyze next to this binary).
    explicit ToneMatchDrumController(InsertController& inserts, RunnerFactory factory = {}, QObject* parent = nullptr);
    ~ToneMatchDrumController() override;

    QVariantMap view() const { return view_; }
    QVariantList sections() const { return sections_; }
    QVariantMap panelValues() const { return values_; }
    int selectedStep() const { return selected_; }
    int layoutRevision() const { return layout_revision_; }
    QString notice() const { return notice_; }
    int appliedSlot() const { return applied_slot_; }
    bool running() const { return runner_ != nullptr; }
    bool active() const { return active_; }

    // A new window session over `base` (the chain flow's model, which outlives
    // the binding): nothing of a previous run stays, and the guitar is chosen.
    void bind(ui_tone_match::ToneMatchModel& base, int track);
    void setRunnerFactory(RunnerFactory factory) { factory_ = std::move(factory); }
    // Rebuilds the view after the chain flow's inputs changed.
    void refresh();

    // "guitar" hands the window back to the chain flow; "kick" and "snare"
    // are this flow's. False while a run goes or for a name that is none.
    Q_INVOKABLE bool setClass(const QString& cls);
    Q_INVOKABLE void setForceMix(bool on);
    Q_INVOKABLE void setGoodEnough(bool on);
    Q_INVOKABLE void match();
    Q_INVOKABLE void stop();
    Q_INVOKABLE void apply();
    Q_INVOKABLE void selectStep(int step);
    Q_INVOKABLE void dismissNotice();

    // What InsertParamSection and InsertParamCell read of an insert model.
    Q_INVOKABLE bool sectionCollapsed(const QString& name) const { return collapsed_.contains(name); }
    Q_INVOKABLE void setSectionCollapsed(const QString& name, bool collapsed);
    Q_INVOKABLE void paramBegin() {}
    Q_INVOKABLE void paramEnd() {}
    Q_INVOKABLE void paramPosition(const QString& key, qreal position);
    Q_INVOKABLE void paramStep(const QString& key, int step);
    Q_INVOKABLE void paramReset(const QString& key);

    // Tests: runs the timer's work now.
    void pollNow() { poll(); }
    ui_tone_match::DrumModel& model() { return *model_; }

signals:
    void changed();
    void layoutChanged();

private:
    void poll();
    void set_notice(const std::string& text);
    const ui_tone_match::CellParam* find_cell(const QString& key) const;
    void edit(const QString& key, double value);
    ui_tone_match::DrumConfig make_config() const;

    InsertController& inserts_;
    RunnerFactory factory_;
    ui_tone_match::ToneMatchModel* base_ = nullptr;
    std::unique_ptr<ui_tone_match::DrumModel> model_;
    std::unique_ptr<ui_tone_match::DrumRunner> runner_;
    QTimer timer_;
    int track_ = -1;
    int selected_ = -1;
    int applied_slot_ = -1;
    int layout_revision_ = 0;
    bool active_ = false;
    QString notice_;
    QSet<QString> collapsed_;
    std::vector<ui_tone_match::CellSection> cells_;
    QVariantMap view_, values_;
    QVariantList sections_;
};

}  // namespace sonora::ui
