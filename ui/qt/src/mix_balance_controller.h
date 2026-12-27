// SPDX-License-Identifier: GPL-3.0-or-later
//
// Qt face of the Mix Balance window (ADR-0315, docs/design/mix-balance-window.md).
// Wraps MixBalanceModel (ui/mix_balance): the QML reads `view` and calls the
// invokables; every decision, string and enabled flag is the model's. The
// offline track render and the analyzer run as separate things polled from a
// timer on the interface thread, and the reference file is read on a worker
// thread. None of them is the audio thread, and nothing here waits for it.
//
// The cards' parameter cells are the Insert panel's own (ADR-0304): this
// object offers the small surface InsertParamSection reads of an
// InsertModel (panelValues, paramPosition, paramStep, section folding), with
// keys that name the card and the step so every card's cells can show at once.
//
// A refusal the operator must see is `notice`, held until dismissed or the
// state changes, never the shell's 2.5 s status line. Opening the window
// starts from a fresh model: nothing of a previous run or session stays.
#pragma once

#include <QObject>
#include <QSet>
#include <QString>
#include <QTimer>
#include <QVariantMap>
#include <functional>
#include <future>
#include <memory>
#include <optional>
#include <utility>

#include "insert_controller.h"
#include "sonora/ui_mix_balance/mix_balance_model.h"
#include "sonora/ui_mix_balance/mix_balance_targets.h"

class QQuickItem;

namespace sonora::ui {

class MixBalanceController : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantMap view READ view NOTIFY changed)
    Q_PROPERTY(QString notice READ notice NOTIFY changed)
    Q_PROPERTY(QVariantMap panelValues READ panelValues NOTIFY changed)
    Q_PROPERTY(int layoutRevision READ layoutRevision NOTIFY layoutChanged)
    Q_PROPERTY(QString helpText READ helpText CONSTANT)
    Q_PROPERTY(double sessionLength READ sessionLength NOTIFY changed)

public:
    using RunnerFactory = std::function<std::unique_ptr<ui_mix_balance::MixRunner>(std::string& why)>;
    // Null where the engine offers no offline per-track render: the model then
    // says so and Analyse stays off.
    using RenderFactory = std::function<std::unique_ptr<ui_mix_balance::TrackRenderer>(std::string& why)>;

    explicit MixBalanceController(InsertController& inserts, RunnerFactory runner = {}, RenderFactory render = {},
                                  QObject* parent = nullptr);
    ~MixBalanceController() override;

    QVariantMap view() const { return view_; }
    QString notice() const { return notice_; }
    QVariantMap panelValues() const { return values_; }
    int layoutRevision() const { return layout_revision_; }
    double sessionLength() const { return session_length_; }
    QString helpText() const;

    // A new window session: a fresh model over the session's tracks.
    Q_INVOKABLE void open();
    Q_INVOKABLE void loadReference(const QString& path);
    Q_INVOKABLE void setGenre(const QString& word);
    Q_INVOKABLE void setReferenceMode(bool on);
    Q_INVOKABLE void selectAll(bool on);
    Q_INVOKABLE void setSelected(const QString& id, bool on);
    Q_INVOKABLE void toggleLeader(const QString& id);
    Q_INVOKABLE void wholeSong();
    Q_INVOKABLE void loudest();
    Q_INVOKABLE void setRegion(double start, double end);
    Q_INVOKABLE void analyse();
    Q_INVOKABLE void stop();
    Q_INVOKABLE void apply();
    Q_INVOKABLE void setApplyScope(const QString& scope);
    // Accept or leave one proposed fader move.
    Q_INVOKABLE void acceptLevel(const QString& id, bool accept);
    // The faders the last Apply moved, back where they were.
    Q_INVOKABLE void restoreFaders();
    Q_INVOKABLE void setAbWith(bool with);
    Q_INVOKABLE void setFolded(const QString& card, bool folded);
    Q_INVOKABLE void setPairsAll(bool all);
    Q_INVOKABLE void dismissNotice();

    // What InsertParamSection and InsertParamCell read of an insert model.
    Q_INVOKABLE bool sectionCollapsed(const QString& name) const { return collapsed_.contains(name); }
    Q_INVOKABLE void setSectionCollapsed(const QString& name, bool collapsed);
    Q_INVOKABLE void paramBegin() {}
    Q_INVOKABLE void paramEnd() {}
    Q_INVOKABLE void paramPosition(const QString& key, qreal position);
    Q_INVOKABLE void paramStep(const QString& key, int step);
    Q_INVOKABLE void paramReset(const QString& key);

    // Where "Open insert panel" goes after Apply: the first strip written.
    Q_PROPERTY(int appliedTrack READ appliedTrack NOTIFY changed)
    Q_PROPERTY(int appliedSlot READ appliedSlot NOTIFY changed)
    int appliedTrack() const { return applied_track_; }
    int appliedSlot() const { return applied_slot_; }

    // Tests: runs the timer's work now.
    void pollNow() { poll(); }
    bool probing() const { return probe_.valid(); }
    ui_mix_balance::MixBalanceModel& model() { return *model_; }

signals:
    void changed();
    void layoutChanged();
    void insertPanelRequested(int track, int slot);

private:
    void poll();
    void poll_render();
    void poll_runner();
    void refresh();
    void set_notice(const std::string& text);
    // The proposal on screen: open() makes a new model, whose result_serial
    // starts again, so the model's epoch is part of it.
    using ProposalId = std::pair<std::uint64_t, std::uint64_t>;
    ProposalId proposal_id() const { return {model_epoch_, model_->result_serial()}; }
    // What an Apply was sent against, kept until the engine answers it.
    struct SentApply {
        int track = -1, slot = -1;
        std::uint64_t generation = 0;   // the session's
        ProposalId proposal;
        std::vector<ui_mix_balance::FaderMove> faders;
    };
    void finish_apply(TimelineDocument::EditAck ack, const std::string& message, const SentApply& sent);
    void finish_restore(TimelineDocument::EditAck ack, const std::string& message, int kept);
    bool strip_mix(const std::string& id, model::TrackMix& out) const;
    int first_written_strip(const model::AddInsert& add) const;
    void fail_run(ui_mix_balance::RunOutcome::Kind kind, const std::string& message);
    const ui_mix_balance::CellParam* find_cell(const QString& key) const;
    void edit(const QString& key, double value);
    ui_mix_balance::Config make_config() const;
    bool strip_slots(const std::string& key, ui_mix_balance::StripSlots& out, int* index = nullptr) const;
    void load_targets();

    InsertController& inserts_;
    RunnerFactory runner_factory_;
    RenderFactory render_factory_;
    std::unique_ptr<ui_mix_balance::MixBalanceModel> model_;
    std::unique_ptr<ui_mix_balance::MixRunner> runner_;
    std::unique_ptr<ui_mix_balance::TrackRenderer> renderer_;
    std::unique_ptr<ui_mix_balance::TrackRenderer> rendered_;  // its scratch files, while the analyser reads them
    ui_mix_balance::MixRequest pending_;
    std::future<ui_tone_match::ReferenceInfo> probe_;
    QTimer timer_;
    int layout_revision_ = 0;
    int applied_track_ = -1, applied_slot_ = -1;
    double session_length_ = 0.0;
    QString notice_;
    bool applying_ = false;   // an Apply sent and not yet answered
    // The proposal whose Apply was lost with the link: the engine may hold it,
    // so it is not sent again until the proposal changes.
    std::optional<ProposalId> unsure_;
    // What the last Apply did to the faders: Edit > Undo does not take a fader back.
    std::vector<ui_mix_balance::FaderMove> moved_faders_;
    std::uint64_t model_epoch_ = 0;   // bumped by open()
    QSet<QString> collapsed_;
    QVariantMap view_, values_;
    std::vector<ui_mix_balance::CellSection> cells_;
    ui_mix_balance::TargetSource targets_;  // the genre table, when its file is found
};

// Sets the window's `mixBalance` property; the caller keeps the result alive,
// and whatever `render` reaches (MixBalanceBounceHost) alive longer.
std::unique_ptr<MixBalanceController> attach_mix_balance(QQuickItem* root, InsertController& inserts,
                                                        MixBalanceController::RenderFactory render = {});

}  // namespace sonora::ui
