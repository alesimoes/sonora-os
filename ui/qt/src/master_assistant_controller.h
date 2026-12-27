// SPDX-License-Identifier: GPL-3.0-or-later
//
// Qt face of the Master Assistant window (ADR-0318,
// docs/design/master-assistant-window.md). Wraps MasterModel (ui/master_assistant):
// the QML reads `view` and calls the invokables; every decision, string and
// enabled flag is the model's. The analyzer runs as a separate process through
// MasterRunner and is polled from a timer on the interface thread; the mix and
// reference files are probed on worker threads. Neither is the audio thread,
// and nothing here waits for it.
//
// Apply is one Compound through the document (MasterAssistantPlanner's plan),
// so undo takes the whole chain back. The Bounce window reads the loudness
// ownership rule through bounceLoudness(), which asks the same predicate the
// planner's chain satisfies; nothing is re-implemented here.
//
// A refusal the operator must see is `notice`, held until dismissed or the
// state changes. Opening the window starts from an empty model: nothing of a
// previous run stays.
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
#include "sonora/ui_master_assistant/master_model.h"

class QQuickItem;

namespace sonora::ui {

class MasterAssistantController : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantMap view READ view NOTIFY changed)
    Q_PROPERTY(QString title READ title CONSTANT)
    Q_PROPERTY(QString notice READ notice NOTIFY changed)
    Q_PROPERTY(QVariantList sections READ sections NOTIFY changed)
    Q_PROPERTY(QVariantMap panelValues READ panelValues NOTIFY changed)
    Q_PROPERTY(int selectedStep READ selectedStep NOTIFY changed)
    Q_PROPERTY(int layoutRevision READ layoutRevision NOTIFY layoutChanged)
    Q_PROPERTY(QString helpText READ helpText CONSTANT)
    // The integrated loudness of the chain the last Apply wrote; below -200
    // when none stands (the Bounce window's override line).
    Q_PROPERTY(qreal lastChainLufs READ lastChainLufs NOTIFY changed)

public:
    using RunnerFactory = std::function<std::unique_ptr<ui_master::MasterRunner>(std::string& why)>;

    // `factory` null: the production runner (sonora-analyze next to this binary).
    explicit MasterAssistantController(InsertController& inserts, RunnerFactory factory = {},
                                       QObject* parent = nullptr);
    ~MasterAssistantController() override;

    QVariantMap view() const { return view_; }
    QString title() const { return QStringLiteral("Master Assistant  -  Master"); }
    QString notice() const { return notice_; }
    QVariantList sections() const { return sections_; }
    QVariantMap panelValues() const { return values_; }
    int selectedStep() const { return selected_; }
    int layoutRevision() const { return layout_revision_; }
    QString helpText() const;
    qreal lastChainLufs() const;

    // A new window session: an empty model.
    Q_INVOKABLE void open();
    Q_INVOKABLE void chooseSource(const QString& path);
    Q_INVOKABLE void chooseReference(const QString& path);
    Q_INVOKABLE void useSonoraCurve();
    Q_INVOKABLE void setLowEnd(const QString& word);
    Q_INVOKABLE void setDestination(const QString& name);
    Q_INVOKABLE void setCustom(double lufs, double ceilingDbtp);
    Q_INVOKABLE void setScopeRegion(bool region);
    Q_INVOKABLE void setRegion(double startS, double endS);
    Q_INVOKABLE void analyse();
    Q_INVOKABLE void stop();
    Q_INVOKABLE void apply();
    Q_INVOKABLE void setAbAfter(bool after);
    Q_INVOKABLE void selectStep(int step);
    Q_INVOKABLE void dismissNotice();
    // The panel of the console the last Apply wrote; nothing when it is gone.
    Q_INVOKABLE void openMasterPanel();

    // What InsertParamSection and InsertParamCell read of an insert model.
    Q_INVOKABLE bool sectionCollapsed(const QString& name) const { return collapsed_.contains(name); }
    Q_INVOKABLE void setSectionCollapsed(const QString& name, bool collapsed);
    Q_INVOKABLE void paramBegin() {}
    Q_INVOKABLE void paramEnd() {}
    Q_INVOKABLE void paramPosition(const QString& key, qreal position);
    Q_INVOKABLE void paramStep(const QString& key, int step);
    Q_INVOKABLE void paramReset(const QString& key);

    // The Bounce window's loudness block (spec 5.9): {owned, normaliseDefault,
    // line, overrideOn, hasGain, gainDb, sumLine, warn, warnLine, chainTarget,
    // notice}. `targetLufs` is the stepper's figure.
    Q_INVOKABLE QVariantMap bounceLoudness(bool overrideOn, double targetLufs) const;
    Q_INVOKABLE QString ownerLostNotice() const;

    // Tests: runs the timer's work now.
    void pollNow() { poll(); }
    bool probing() const { return src_probe_.valid() || ref_probe_.valid(); }
    ui_master::MasterModel& model() { return *model_; }

signals:
    void changed();
    void layoutChanged();
    // After Apply, "Open Master strip" asks the shell to show the console's insert panel.
    void insertPanelRequested(int track, int slot);

private:
    void poll();
    void refresh();
    void set_notice(const std::string& text);
    const ui_tone_match::CellParam* find_cell(const QString& key) const;
    void edit(const QString& key, double value);
    ui_master::Config make_config() const;
    bool describe(const std::string& plugin_id, const std::string& param_id, ui_tone_match::CellParam& out) const;
    void start_probe(const QString& path, bool source);

    InsertController& inserts_;
    RunnerFactory factory_;
    std::unique_ptr<ui_master::MasterModel> model_;
    std::unique_ptr<ui_master::MasterRunner> runner_;
    std::future<ui_tone_match::ReferenceInfo> src_probe_, ref_probe_;
    QTimer timer_;
    int selected_ = -1;
    int layout_revision_ = 0;
    QString notice_;
    QSet<QString> collapsed_;
    std::vector<ui_tone_match::CellSection> cells_;
    QVariantMap view_, values_;
    QVariantList sections_;
    // The chain the last Apply wrote: the console's insert id and the
    // loudness it was measured at.
    model::Id chain_console_ = 0;
    double chain_lufs_ = -1000.0;
};

// Sets the window's `masterAssistant` property; the caller keeps the result alive.
std::unique_ptr<MasterAssistantController> attach_master_assistant(QQuickItem* root, InsertController& inserts);

}  // namespace sonora::ui
