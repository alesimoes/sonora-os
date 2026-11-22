// SPDX-License-Identifier: GPL-3.0-or-later
//
// Qt face of the Tone Match window (ADR-0309, docs/design/tone-match.md).
// Wraps ToneMatchModel (ui/tone_match): the QML reads `view` and calls the
// invokables; every decision, string and enabled flag is the model's. The
// analyzer runs as a separate process through ToneMatchRunner and is polled
// from a timer on the interface thread; the reference file is read on a
// worker thread. Neither is the audio thread, and nothing here waits for it.
//
// The chain's parameter cells are the Insert panel's own (ADR-0304): this
// object offers the small surface InsertParamSection reads of an
// InsertModel (panelValues, paramPosition, paramStep, section folding) for
// the selected step of the proposal.
//
// A refusal the operator must see is `notice`, held until dismissed or the
// state changes, never the shell's 2.5 s status line. Opening the window
// starts from an empty model: nothing of a previous run or session stays.
#pragma once

#include <QObject>
#include <QSet>
#include <QString>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>
#include <functional>
#include <future>
#include <memory>

#include "insert_controller.h"
#include "tone_match_drum_controller.h"
#include "tone_match_neural_controller.h"
#include "sonora/ui_tone_match/tone_match_model.h"

class QQuickItem;

namespace sonora::ui {

class ToneMatchController : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantMap view READ view NOTIFY changed)
    Q_PROPERTY(QString title READ title NOTIFY changed)
    Q_PROPERTY(QString notice READ notice NOTIFY changed)
    Q_PROPERTY(QVariantList sections READ sections NOTIFY changed)
    Q_PROPERTY(QVariantMap panelValues READ panelValues NOTIFY changed)
    Q_PROPERTY(int selectedStep READ selectedStep NOTIFY changed)
    Q_PROPERTY(int layoutRevision READ layoutRevision NOTIFY layoutChanged)
    Q_PROPERTY(QVariantList minPeaks READ minPeaks NOTIFY referenceChanged)
    Q_PROPERTY(QVariantList maxPeaks READ maxPeaks NOTIFY referenceChanged)
    Q_PROPERTY(QString helpText READ helpText CONSTANT)
    // The neural flow (docs/design/tone-match-neural.md): modes, tiers, the
    // Tone tab and the library. Same window, same reference, region and DI.
    Q_PROPERTY(QObject* neural READ neural CONSTANT)
    // The drum flow (docs/design/tone-match-drum.md): Kick and Snare in the
    // class row. `drumClass` is the operator's choice, "guitar" until changed.
    Q_PROPERTY(QObject* drum READ drum CONSTANT)
    Q_PROPERTY(QString drumClass READ drumClass NOTIFY changed)
    Q_PROPERTY(bool drumMode READ drumMode NOTIFY changed)
    // The one status line of the Match tab: the chain search's while it has a
    // run or a result, else the neural flow's own, else the input guidance.
    Q_PROPERTY(QString statusLine READ statusLine NOTIFY changed)
    Q_PROPERTY(bool statusHeld READ statusHeld NOTIFY changed)

public:
    using RunnerFactory = std::function<std::unique_ptr<ui_tone_match::ToneMatchRunner>(std::string& why)>;

    // `factory` null: the production runner (sonora-analyze next to this binary).
    explicit ToneMatchController(InsertController& inserts, RunnerFactory factory = {},
                                 QObject* parent = nullptr);
    ~ToneMatchController() override;

    QVariantMap view() const { return view_; }
    QString title() const;
    QString notice() const { return notice_; }
    QVariantList sections() const { return sections_; }
    QVariantMap panelValues() const { return values_; }
    int selectedStep() const { return selected_; }
    int layoutRevision() const { return layout_revision_; }
    QVariantList minPeaks() const { return min_peaks_; }
    QVariantList maxPeaks() const { return max_peaks_; }
    QString helpText() const;
    ToneMatchNeuralController* neural() const { return neural_.get(); }
    ToneMatchDrumController* drum() const { return drum_.get(); }
    bool drumMode() const { return drum_->active(); }
    QString drumClass() const;
    QString statusLine() const;
    bool statusHeld() const;
    // Where the neural fit writes its model and the library looks.
    void setSessionFolderSource(std::function<std::string()> folder);

    // A new window session on display track `track`: an empty model.
    Q_INVOKABLE void open(int track);
    Q_INVOKABLE void loadReference(const QString& path);
    Q_INVOKABLE void chooseDi(const QString& path);
    Q_INVOKABLE void suggest();
    Q_INVOKABLE void useRegion();
    Q_INVOKABLE void dragStart(double seconds);
    Q_INVOKABLE void dragEnd(double seconds);
    Q_INVOKABLE void setIsolationOn(bool on);
    Q_INVOKABLE void setBackendMl(bool ml);
    // "guitar", "kick" or "snare"; refused while a search or a fit runs.
    Q_INVOKABLE void setClass(const QString& cls);
    Q_INVOKABLE void match();
    Q_INVOKABLE void stop();
    Q_INVOKABLE void apply();
    Q_INVOKABLE void setAbMine(bool mine);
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

    // The display track the window was opened on, and the first slot Apply filled.
    Q_PROPERTY(int track READ track NOTIFY changed)
    Q_PROPERTY(int appliedSlot READ appliedSlot NOTIFY changed)
    int track() const { return track_; }
    int appliedSlot() const { return applied_slot_; }

    // Tests: runs the timer's work now.
    void pollNow() { poll(); }
    bool probing() const { return probe_.valid(); }
    ui_tone_match::ToneMatchModel& model() { return *model_; }
    // A chain search or a neural fit runs: the inputs are fixed meanwhile.
    bool busy() const {
        return runner_ != nullptr || (neural_ && neural_->running()) || (drum_ && drum_->running());
    }

signals:
    void changed();
    void layoutChanged();
    void referenceChanged();
    void insertPanelRequested(int track, int slot);

private:
    void poll();
    void refresh();
    void set_notice(const std::string& text);
    void overlay_drum_view();
    const ui_tone_match::CellParam* find_cell(const QString& key) const;
    void edit(const QString& key, double value);
    ui_tone_match::Config make_config() const;

    InsertController& inserts_;
    RunnerFactory factory_;
    std::unique_ptr<ui_tone_match::ToneMatchModel> model_;
    std::unique_ptr<ui_tone_match::ToneMatchRunner> runner_;
    std::unique_ptr<ToneMatchNeuralController> neural_;
    std::unique_ptr<ToneMatchDrumController> drum_;
    std::future<ui_tone_match::ReferenceInfo> probe_;
    QTimer timer_;
    int track_ = -1;
    int selected_ = -1;
    int applied_slot_ = -1;
    int layout_revision_ = 0;
    QString notice_;
    QSet<QString> collapsed_;
    std::vector<ui_tone_match::CellSection> cells_;
    QVariantMap view_, values_;
    QVariantList sections_, min_peaks_, max_peaks_;
};

// Sets the window's `toneMatch` property; the caller keeps the result alive.
// `session_folder`: the engine's session folder, where the neural fit writes
// its model; unset, the fit says there is nowhere to write.
std::unique_ptr<ToneMatchController> attach_tone_match(QQuickItem* root, InsertController& inserts,
                                                       std::function<std::string()> session_folder = {});

}  // namespace sonora::ui
