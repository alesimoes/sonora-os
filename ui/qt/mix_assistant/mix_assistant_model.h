// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Mix Assistant window's model (docs/design/mix-assistant-window.md,
// ADR-0307). Suggest asks the engine for the native plan (mix.plan.propose)
// and, when Claude is on and a key is stored, for the session's features
// (mix.features) to send through the runner; the steps of both land in one
// list, each badged with its source, as diffs the operator checks. Apply
// sends the checked members as ONE undo step (mix.plan.apply).
//
// The model decides nothing about the mix and edits nothing: it shows, and it
// sends the operator's checked members back to the engine, which refuses a
// stale plan. Claude never hides a native step: a Claude problem is a line of
// text with its reason, beside the native group.
#pragma once

#include <QObject>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "applied_report.h"
#include "assistant_core.h"
#include "assistant_runner.h"
#include "claude_status.h"
#include "engine_adapter.h"
#include "features_source.h"
#include "sonora/assistant/settings.h"
#include "sonora/model/model.h"
#include "step_diff.h"

namespace sonora::ui {

class MixAssistantModel : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool open READ open WRITE setOpen NOTIFY openChanged)
    // Whether the engine announced mix.assist; false: the window says so and
    // offers no Suggest.
    Q_PROPERTY(bool available READ available NOTIFY changed)
    Q_PROPERTY(QString intent READ intent WRITE setIntent NOTIFY changed)
    Q_PROPERTY(int scope READ scope WRITE setScope NOTIFY changed)
    Q_PROPERTY(QStringList scopes READ scopes CONSTANT)
    // ADR-0336: the space style, only for the scopes that plan a space (All,
    // Space). Index 0 is Auto (the reference or the role default).
    Q_PROPERTY(int style READ style WRITE setStyle NOTIFY changed)
    Q_PROPERTY(QStringList styles READ styles CONSTANT)
    Q_PROPERTY(bool styleEnabled READ styleEnabled NOTIFY changed)
    // The style an owner's reference analysis registered ("refx:<tag>"), sent
    // instead of the drop-down's choice until one is picked again; "" when none.
    Q_PROPERTY(QString referenceStyle READ referenceStyle NOTIFY changed)
    // The "From reference..." panel (RefxPanelModel); null where not built.
    Q_PROPERTY(QObject* refx READ refx CONSTANT)
    Q_PROPERTY(QString state READ state NOTIFY changed)
    Q_PROPERTY(QString status READ status NOTIFY changed)
    // "": plain, "secondary", "caution" or "alarm".
    Q_PROPERTY(QString statusKind READ statusKind NOTIFY changed)
    Q_PROPERTY(QVariantList nativeSteps READ nativeSteps NOTIFY changed)
    Q_PROPERTY(QVariantList claudeSteps READ claudeSteps NOTIFY changed)
    // Said in the native group when it has no step ("nothing to change").
    Q_PROPERTY(QString nativeNote READ nativeNote NOTIFY changed)
    // The Claude group is drawn only when a Claude request was made.
    Q_PROPERTY(bool claudeGroup READ claudeGroup NOTIFY changed)
    Q_PROPERTY(bool claudePending READ claudePending NOTIFY changed)
    // Why Claude cannot answer, from unavailable_text(); empty when it can.
    Q_PROPERTY(QString claudeLine READ claudeLine NOTIFY changed)
    Q_PROPERTY(QString claudeDetail READ claudeDetail NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(bool canSuggest READ canSuggest NOTIFY changed)
    Q_PROPERTY(bool canApply READ canApply NOTIFY changed)
    Q_PROPERTY(int checkedCount READ checkedCount NOTIFY changed)
    Q_PROPERTY(int totalCount READ totalCount NOTIFY changed)
    Q_PROPERTY(QString countText READ countText NOTIFY changed)
    Q_PROPERTY(QString applyLabel READ applyLabel NOTIFY changed)
    // What the last Apply did, by place (applied_report.h): [{text, track}],
    // track = mixer index or -1. Kept until the next Suggest or a new session.
    Q_PROPERTY(QVariantList appliedLines READ appliedLines NOTIFY changed)
    Q_PROPERTY(QString appliedText READ appliedText NOTIFY changed)
    // After a stale refusal the list is kept to be read, not edited.
    Q_PROPERTY(bool listLocked READ listLocked NOTIFY changed)

public:
    struct Hooks {
        // Queues an Engine-domain command; its seq, or 0 when not sent.
        std::function<std::uint64_t(const std::string& command, const std::string& argument)> send;
        std::function<bool()> engine_offers;
        // The session the interface shows (values the diffs start from).
        std::function<model::Snapshot()> snapshot;
    };

    MixAssistantModel(Hooks hooks, AssistantRunner& runner, FeaturesSource& features,
                      QObject* parent = nullptr);

    // From the shell's reply hooks for mix.plan.propose and mix.plan.apply.
    void on_reply(const CommandOutcome& reply);

    // The operator's Claude Code state (ADR-0332). Null: not consulted. When it
    // is not Available the Claude layer says why and the native steps go on.
    void setClaudeStatus(ClaudeStatusModel* status) { claude_status_ = status; }

    Q_INVOKABLE void suggest();
    Q_INVOKABLE void apply();
    Q_INVOKABLE void setChecked(const QString& key, bool checked);
    // The footer's Cancel: drops what is in flight, or closes when nothing is.
    Q_INVOKABLE void cancel();
    // The Claude group's own Cancel: drops the Claude answer only.
    Q_INVOKABLE void cancelClaude();
    Q_INVOKABLE void toggleOpen() { setOpen(!open_); }
    // A new session: forgets every plan and refusal; the operator's intent and
    // scope stay.
    Q_INVOKABLE void reset();

    bool open() const { return open_; }
    void setOpen(bool on);
    bool available() const;
    QString intent() const { return intent_; }
    void setIntent(const QString& text);
    int scope() const { return scope_; }
    void setScope(int index);
    static QStringList scopes();
    int style() const { return style_; }
    void setStyle(int index);
    static QStringList styles();
    bool styleEnabled() const;
    QString referenceStyle() const { return QString::fromStdString(ref_style_); }
    QObject* refx() const { return refx_; }
    void setRefx(QObject* panel) { refx_ = panel; }
    // Plans with the registered style `refx:<tag>`: sets the scope to Space
    // when it would not plan a space, and asks for the plan the ordinary way
    // (visible diff, one Apply, one undo). False, with `said`, when no plan
    // was asked for; the style stays chosen so Suggest can be pressed.
    bool use_reference_style(const std::string& tag, std::string& said);
    // A new session: the engine forgot its registered styles.
    void forget_reference_style();
    QString state() const;
    QString status() const;
    QString statusKind() const;
    QVariantList nativeSteps() const { return steps_of(assistant::Source::Native); }
    QVariantList claudeSteps() const { return steps_of(assistant::Source::Claude); }
    QString nativeNote() const { return native_note_; }
    bool claudeGroup() const { return claude_group_; }
    bool claudePending() const { return claude_pending_; }
    QString claudeLine() const { return claude_line_; }
    QString claudeDetail() const { return claude_detail_; }
    bool busy() const { return native_pending_ || claude_pending_ || applying_; }
    bool canSuggest() const;
    bool canApply() const;
    int checkedCount() const;
    int totalCount() const { return static_cast<int>(steps_.size()); }
    QString countText() const;
    QString applyLabel() const;
    bool listLocked() const { return stale_; }
    QVariantList appliedLines() const;
    QString appliedText() const;

signals:
    void openChanged();
    void changed();

private:
    struct Step {
        assistant::Source source = assistant::Source::Native;
        api::MixPlanStep wire;
        std::uint64_t revision = 0;
        bool checked = false;
        StepPreview preview;
    };

    void handle_propose(const CommandOutcome& reply);
    void handle_apply(const CommandOutcome& reply);
    void on_features(bool ok, const std::string& text);
    void on_claude(quint64 ticket, const ClaudeAnswer& answer);
    void add_steps(assistant::Source source, const std::vector<api::MixPlanStep>& wire,
                   std::uint64_t revision);
    void hold(const std::string& text, const char* kind);
    void drop_requests();
    void clear_plan();
    QVariantList steps_of(assistant::Source source) const;

    Hooks hooks_;
    AssistantRunner& runner_;
    FeaturesSource& features_;
    ClaudeStatusModel* claude_status_ = nullptr;
    bool open_ = false;
    QString intent_;
    int scope_ = 0;
    int style_ = 0;
    std::string ref_style_;
    QObject* refx_ = nullptr;
    std::vector<Step> steps_;
    // Read at Apply from the session as it was; shown once the engine says Ok.
    std::vector<AppliedLine> applying_report_;
    std::vector<AppliedLine> applied_;
    std::string held_;           // an apply's result, until the next Suggest
    const char* held_kind_ = "";
    QString native_note_;
    bool suggested_ = false;
    bool native_pending_ = false;
    bool claude_group_ = false;
    bool claude_pending_ = false;
    bool applying_ = false;
    bool stale_ = false;
    int analysing_ = 0;          // tracks the engine has not measured yet
    QString claude_line_;
    QString claude_detail_;
    std::uint64_t propose_seq_ = 0;
    std::uint64_t apply_seq_ = 0;
    std::uint64_t features_seq_ = 0;
    std::uint64_t claude_ticket_ = 0;
};

}  // namespace sonora::ui
