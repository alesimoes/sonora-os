// SPDX-License-Identifier: GPL-3.0-or-later
//
// Qt face of the neural Tone Match flow (docs/design/tone-match-neural.md,
// ADR-0323/0324): modes, the fit's progress, tiers, the Tone tab's ten
// controls, the model library, Apply. Wraps NeuralModel (ui/tone_match); the
// QML reads `view` and `library` and calls the invokables, every decision and
// string is the model's. The fit runs as a separate process through
// NeuralRunner, polled from a timer on the interface thread: never the audio
// thread, and nothing here waits for it.
//
// The reference, region and DI are the chain flow's: ToneMatchController owns
// them and binds this object to its model whenever a window session opens.
//
// Cancel kills the child and writes nothing to the session; only `keepBest`
// or `apply` put a model on the strip, as one undo step. A refusal the
// operator must see is `notice`, held until dismissed or the state changes.
#pragma once

#include <QObject>
#include <QSet>
#include <QString>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>
#include <functional>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "insert_controller.h"
#include "tone_shelf_controller.h"
#include "sonora/ui_tone_match/model_slot.h"
#include "sonora/ui_tone_match/neural_model.h"
#include "sonora/ui_tone_match/tone_library.h"

namespace sonora::ui {

class ToneMatchNeuralController : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantMap view READ view NOTIFY changed)
    Q_PROPERTY(QVariantMap library READ library NOTIFY changed)
    Q_PROPERTY(QVariantList sections READ sections NOTIFY changed)
    Q_PROPERTY(QVariantMap panelValues READ panelValues NOTIFY changed)
    Q_PROPERTY(int layoutRevision READ layoutRevision NOTIFY layoutChanged)
    Q_PROPERTY(QString notice READ notice NOTIFY changed)
    Q_PROPERTY(int appliedSlot READ appliedSlot NOTIFY changed)
    Q_PROPERTY(bool running READ running NOTIFY changed)
    Q_PROPERTY(QObject* shelf READ shelf CONSTANT)

public:
    using RunnerFactory = std::function<std::unique_ptr<ui_tone_match::NeuralRunner>(std::string& why)>;

    // `factory` null: the production runner (sonora-analyze next to this binary).
    explicit ToneMatchNeuralController(InsertController& inserts, RunnerFactory factory = {},
                                       QObject* parent = nullptr);
    ~ToneMatchNeuralController() override;

    QVariantMap view() const { return view_; }
    QVariantMap library() const { return library_; }
    QVariantList sections() const { return sections_; }
    QVariantMap panelValues() const { return values_; }
    int layoutRevision() const { return layout_revision_; }
    QString notice() const { return notice_; }
    int appliedSlot() const { return applied_slot_; }
    bool running() const { return runner_ != nullptr; }
    // The shared tone library section of the Library tab.
    QObject* shelf() const { return shelf_; }
    ToneShelfController* shelfController() const { return shelf_; }

    // A new window session over `base` (the chain flow's model, which outlives
    // the binding): nothing of a previous fit or session stays.
    void bind(ui_tone_match::ToneMatchModel& base, int track);
    // Where the model and its card are written and the library looks: the
    // engine's session folder. Empty or unset: nowhere to write, said so.
    void setSessionFolderSource(std::function<std::string()> folder);
    void setRunnerFactory(RunnerFactory factory) { factory_ = std::move(factory); }
    // Apply's second half (model_slot.h): how plugin.file.set is sent. The
    // refusals are held as this controller's notice. onFileReply is handed
    // every plugin.file.set reply and says whether it was this one's.
    void setFileLink(ui_tone_match::ModelSlotApply::Link link);
    bool onFileReply(uint64_t seq, bool ok, const std::string& message);
    ui_tone_match::ModelSlotApply::State modelSlotState() const { return slot_apply_.state(); }
    void setLibraryPaths(const ui_tone_match::LibraryPaths& paths);
    // No CUDA device: the pre-start confirm row (spec section 8). The default
    // looks for the driver's device node; the trainer decides the device.
    void setGpuAvailable(bool gpu);
    void setPreviewAvailable(bool available);
    // Rebuilds the view after the chain flow's inputs changed.
    void refresh();

    Q_INVOKABLE void setMode(const QString& key);
    Q_INVOKABLE void chooseDry(const QString& path);
    Q_INVOKABLE void clearDry();
    Q_INVOKABLE void setBestBudget(bool best);
    Q_INVOKABLE void setGoodEnough(bool on);
    Q_INVOKABLE void match();
    Q_INVOKABLE void startOnCpu();
    Q_INVOKABLE void stop();
    Q_INVOKABLE void keepBest();
    Q_INVOKABLE void apply();
    Q_INVOKABLE void saveAsPreset();
    Q_INVOKABLE void setAbSource(int source);
    Q_INVOKABLE void dismissNotice();

    // The library tab. Names are validated; a refusal is `notice`.
    Q_INVOKABLE void refreshLibrary();
    Q_INVOKABLE void openTone(const QString& sha);
    Q_INVOKABLE bool renameTone(const QString& sha, const QString& name);
    Q_INVOKABLE bool deleteTone(const QString& sha);
    Q_INVOKABLE void loadPreset(const QString& sha);
    Q_INVOKABLE bool renamePreset(const QString& sha, const QString& name);
    Q_INVOKABLE bool deletePreset(const QString& sha);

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
    ui_tone_match::NeuralModel& model() { return *model_; }

signals:
    void changed();
    void layoutChanged();

private:
    void poll();
    void start_run(bool on_cpu);
    void after_fit();
    void sync_tone_details();
    void check_asset();
    bool submit(const tonematch::ToneModelAsset& asset, const ui_tone_match::ToneValues& values);
    void load_model_into_insert();
    void follow_apply();
    void set_notice(const std::string& text);
    std::string folder() const;
    std::set<std::string> models_in_use() const;
    ui_tone_match::NeuralConfig make_config() const;

    InsertController& inserts_;
    RunnerFactory factory_;
    ui_tone_match::ToneMatchModel* base_ = nullptr;
    std::unique_ptr<ui_tone_match::NeuralModel> model_;
    std::unique_ptr<ui_tone_match::NeuralRunner> runner_;
    ui_tone_match::ToneLibrary lib_{ui_tone_match::LibraryPaths{}};
    std::function<std::string()> folder_;
    QTimer timer_;
    int track_ = -1;
    int applied_slot_ = -1;
    // The insert the last Apply made and the model it waits for.
    ui_tone_match::ModelSlotApply slot_apply_;
    ToneShelfController* shelf_ = nullptr;  // a child: goes with this object
    uint64_t applied_insert_ = 0;
    std::string applied_model_;
    // Every model an Apply of this run put on a strip, undo included: a redo
    // would bring back an insert whose model was deleted.
    std::set<std::string> applied_shas_;
    int layout_revision_ = 0;
    bool gpu_ = true;
    bool preview_ = false;
    QString notice_;
    QSet<QString> collapsed_;
    std::vector<ui_tone_match::CellSection> cells_;
    QVariantMap view_, library_, values_;
    QVariantList sections_;
};

}  // namespace sonora::ui
