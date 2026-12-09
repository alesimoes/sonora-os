// SPDX-License-Identifier: GPL-3.0-or-later
#include "mix_assistant_model.h"

#include <QVariantMap>
#include <algorithm>
#include <utility>

#include "sonora/api/mix_assist.h"
#include "sonora/assistant/feature_bundle_json.h"

namespace sonora::ui {
namespace {

// The drop-down's order; the first is the default (open question 3).
constexpr api::MixPlanScope kScopeOrder[] = {api::MixPlanScope::All, api::MixPlanScope::Gain,
                                             api::MixPlanScope::Buses,
                                             api::MixPlanScope::Parallel,
                                             api::MixPlanScope::Space};
// The engine's space library ids (ADR-0336), in the drop-down's order after
// Auto; the engine refuses an id it does not know, so a drift is loud.
struct StyleChoice {
    const char* id;
    const char* label;
};
constexpr StyleChoice kStyles[] = {{"", "Auto"},
                                   {"tight_room", "Tight Room"},
                                   {"warm_plate", "Warm Plate"},
                                   {"wide_hall", "Wide Hall"},
                                   {"dark_chamber", "Dark Chamber"},
                                   {"slap_and_echo", "Slap and Echo"}};
constexpr int kStyleCount = static_cast<int>(sizeof kStyles / sizeof kStyles[0]);
constexpr int kScopeCount = static_cast<int>(sizeof kScopeOrder / sizeof kScopeOrder[0]);

QString key_of(assistant::Source source, const std::string& id) {
    return QString::fromLatin1(source == assistant::Source::Claude ? "c:" : "n:") +
           QString::fromStdString(id);
}

QVariantMap row_map(const DiffRow& row) {
    QVariantMap m;
    m.insert(QStringLiteral("subject"), QString::fromStdString(row.subject));
    m.insert(QStringLiteral("field"), QString::fromStdString(row.field));
    m.insert(QStringLiteral("before"), QString::fromStdString(row.before));
    m.insert(QStringLiteral("after"), QString::fromStdString(row.after));
    return m;
}

QString steps_word(int n) { return QString::number(n) + (n == 1 ? " step" : " steps"); }

}  // namespace

MixAssistantModel::MixAssistantModel(Hooks hooks, AssistantRunner& runner,
                                     FeaturesSource& features, QObject* parent)
    : QObject(parent), hooks_(std::move(hooks)), runner_(runner), features_(features) {
    connect(&runner_, &AssistantRunner::answered, this, &MixAssistantModel::on_claude);
}

QStringList MixAssistantModel::scopes() {
    return {QStringLiteral("All"), QStringLiteral("Gain"), QStringLiteral("Buses"),
            QStringLiteral("Parallel"), QStringLiteral("Space")};
}

QStringList MixAssistantModel::styles() {
    QStringList out;
    for (const StyleChoice& s : kStyles) out << QString::fromLatin1(s.label);
    return out;
}

bool MixAssistantModel::styleEnabled() const {
    return kScopeOrder[scope_] == api::MixPlanScope::All ||
           kScopeOrder[scope_] == api::MixPlanScope::Space;
}

void MixAssistantModel::setStyle(int index) {
    if (index < 0 || index >= kStyleCount || index == style_) return;
    style_ = index;
    ref_style_.clear();  // picking a library style takes the reference's place
    emit changed();
}

bool MixAssistantModel::use_reference_style(const std::string& tag, std::string& said) {
    ref_style_ = std::string(api::kRefxStylePrefix) + tag;
    if (!styleEnabled()) setScope(kScopeCount - 1);  // Space is last
    emit changed();
    if (!canSuggest()) {
        said = available() ? "the assistant is busy; press Suggest when it is done."
                           : "the engine does not offer the assistant.";
        return false;
    }
    suggest();
    return true;
}

void MixAssistantModel::forget_reference_style() {
    if (ref_style_.empty()) return;
    ref_style_.clear();
    emit changed();
}

bool MixAssistantModel::available() const {
    return hooks_.engine_offers && hooks_.engine_offers();
}

void MixAssistantModel::setOpen(bool on) {
    if (on == open_) return;
    // A first look at Claude Code, off the UI thread, so the reason is known
    // by the time the operator presses Suggest.
    if (on && claude_status_) claude_status_->ensureChecked();
    // Closing drops what is in flight, and opening starts clean: a plan kept
    // from earlier would be a plan on a session that may have moved.
    reset();
    open_ = on;
    emit openChanged();
    emit changed();
}

void MixAssistantModel::setIntent(const QString& text) {
    const QString clamped = QString::fromStdString(clamp_intent(text.toStdString()));
    if (clamped == intent_) return;
    intent_ = clamped;
    emit changed();
}

void MixAssistantModel::setScope(int index) {
    if (index < 0 || index >= kScopeCount || index == scope_) return;
    scope_ = index;
    emit changed();
}

bool MixAssistantModel::canSuggest() const {
    return available() && !busy();
}

int MixAssistantModel::checkedCount() const {
    return static_cast<int>(std::count_if(steps_.begin(), steps_.end(),
                                          [](const Step& s) { return s.checked; }));
}

bool MixAssistantModel::canApply() const {
    return !stale_ && !applying_ && checkedCount() > 0;
}

QString MixAssistantModel::countText() const {
    return QString::number(checkedCount()) + " of " + steps_word(totalCount()) + " checked";
}

QString MixAssistantModel::applyLabel() const {
    return checkedCount() > 0 ? QString("Apply (%1)").arg(checkedCount()) : QStringLiteral("Apply");
}

QString MixAssistantModel::state() const {
    if (!available()) return QStringLiteral("unavailable");
    if (applying_) return QStringLiteral("applying");
    if (native_pending_) return QStringLiteral("planning");
    if (claude_pending_) return QStringLiteral("claude");
    if (stale_) return QStringLiteral("stale");
    return suggested_ || !steps_.empty() ? QStringLiteral("ready") : QStringLiteral("idle");
}

QString MixAssistantModel::status() const {
    if (!available()) return QStringLiteral("The engine does not offer the Mix Assistant.");
    if (!held_.empty()) return QString::fromStdString(held_);
    if (native_pending_) return QStringLiteral("Planning...");
    if (claude_pending_) return QStringLiteral("Native ready. Waiting for Claude.");
    if (analysing_ > 0)
        return QString("Analysing %1, suggest again when done.")
            .arg(analysing_ == 1 ? QStringLiteral("1 track") : QString::number(analysing_) + " tracks");
    if (!suggested_) return QStringLiteral("Native planners run on this machine.");
    return {};
}

QString MixAssistantModel::statusKind() const {
    if (!available()) return QStringLiteral("caution");
    if (!held_.empty()) return QString::fromLatin1(held_kind_);
    if (native_pending_ || claude_pending_ || analysing_ > 0 || !suggested_)
        return QStringLiteral("secondary");
    return {};
}

QVariantList MixAssistantModel::steps_of(assistant::Source source) const {
    QVariantList out;
    for (const Step& s : steps_) {
        if (s.source != source) continue;
        QVariantMap m;
        m.insert(QStringLiteral("key"), key_of(s.source, s.wire.id));
        m.insert(QStringLiteral("source"), QString::fromLatin1(assistant::source_label(s.source)));
        m.insert(QStringLiteral("title"), QString::fromStdString(s.wire.title));
        m.insert(QStringLiteral("reason"), QString::fromStdString(s.wire.reason));
        m.insert(QStringLiteral("checked"), s.checked);
        m.insert(QStringLiteral("note"), QString::fromStdString(s.preview.note));
        QVariantList rows;
        for (const DiffRow& r : s.preview.rows) rows.push_back(row_map(r));
        m.insert(QStringLiteral("rows"), rows);
        out.push_back(m);
    }
    return out;
}

void MixAssistantModel::drop_requests() {
    propose_seq_ = 0;
    apply_seq_ = 0;
    features_.forget(features_seq_);
    features_seq_ = 0;
    runner_.cancel();
    claude_ticket_ = 0;
    native_pending_ = false;
    claude_pending_ = false;
    applying_ = false;
}

QVariantList MixAssistantModel::appliedLines() const {
    QVariantList out;
    for (const AppliedLine& l : applied_) {
        QVariantMap m;
        m.insert(QStringLiteral("text"), QString::fromStdString(l.text));
        m.insert(QStringLiteral("track"), l.track == kNoTrack ? -1 : static_cast<int>(l.track));
        out.push_back(m);
    }
    return out;
}

QString MixAssistantModel::appliedText() const {
    return QString::fromStdString(applied_report_text(applied_));
}

void MixAssistantModel::clear_plan() {
    applied_.clear();
    applying_report_.clear();
    steps_.clear();
    held_.clear();
    native_note_.clear();
    claude_group_ = false;
    claude_line_.clear();
    claude_detail_.clear();
    analysing_ = 0;
    stale_ = false;
    suggested_ = false;
}

void MixAssistantModel::reset() {
    drop_requests();
    clear_plan();
    emit changed();
}

void MixAssistantModel::hold(const std::string& text, const char* kind) {
    held_ = text;
    held_kind_ = kind;
}

void MixAssistantModel::suggest() {
    if (!canSuggest()) return;
    drop_requests();
    clear_plan();
    suggested_ = true;
    native_pending_ = true;
    propose_seq_ = hooks_.send(api::kCommandProposeMixPlan,
                               api::encode_mix_plan_request(
                                   kScopeOrder[scope_],
                                   styleEnabled() ? (ref_style_.empty() ? std::string(kStyles[style_].id) : ref_style_)
                                                  : std::string()));
    if (propose_seq_ == 0) {
        native_pending_ = false;
        hold("The request to the engine was not sent.", "alarm");
    }

    // Claude: the reason it will not answer is shown from the first press;
    // when it will, the features go out and the group waits.
    const assistant::Unavailable why = runner_.ready();
    if (why != assistant::Unavailable::SwitchedOff && claude_status_ &&
        !claude_status_->available()) {
        // Only the Claude layer is unavailable; the native group is unaffected.
        claude_line_ = QStringLiteral("Claude layer unavailable: ") + claude_status_->reason();
    } else if (why != assistant::Unavailable::None) {
        claude_line_ = QString::fromUtf8(assistant::unavailable_text(why));
    } else {
        claude_group_ = true;
        claude_pending_ = true;
        features_seq_ = features_.request(
            [this](bool ok, const std::string& text) { on_features(ok, text); });
    }
    emit changed();
}

void MixAssistantModel::on_features(bool ok, const std::string& text) {
    features_seq_ = 0;
    if (!claude_pending_) return;
    if (!ok) {
        claude_pending_ = false;
        claude_group_ = false;
        claude_line_ = QString::fromUtf8(assistant::unavailable_text(assistant::Unavailable::ApiError));
        claude_detail_ = QString::fromStdString("session features: " + text);
        emit changed();
        return;
    }
    assistant::FeatureBundle bundle;
    std::string error;
    if (assistant::decode_bundle_json(text, bundle, error)) {
        analysing_ = static_cast<int>(std::count_if(
            bundle.tracks.begin(), bundle.tracks.end(),
            [](const assistant::TrackFeatures& t) { return !t.measured.measured; }));
    }
    claude_ticket_ = runner_.ask(text, intent_.toStdString(), hooks_.snapshot());
    emit changed();
}

void MixAssistantModel::on_claude(quint64 ticket, const ClaudeAnswer& answer) {
    if (ticket != claude_ticket_ || !claude_pending_) return;
    claude_ticket_ = 0;
    claude_pending_ = false;
    if (answer.why == assistant::Unavailable::None) {
        add_steps(assistant::Source::Claude, answer.steps, answer.base_revision);
    } else {
        // The reason sits under the native group; an empty Claude group
        // beside it would say the same thing twice.
        claude_group_ = false;
        claude_line_ = QString::fromUtf8(assistant::unavailable_text(answer.why));
        claude_detail_ = QString::fromStdString(answer.detail);
    }
    emit changed();
}

void MixAssistantModel::add_steps(assistant::Source source,
                                  const std::vector<api::MixPlanStep>& wire,
                                  std::uint64_t revision) {
    const model::Snapshot at = hooks_.snapshot();
    std::vector<Step> added;
    for (const api::MixPlanStep& w : wire) {
        Step s;
        s.source = source;
        s.wire = w;
        s.revision = revision;
        // Nothing from Claude is pre-applied (open question 2).
        s.checked = source == assistant::Source::Native;
        s.preview = preview_step(at, w.members);
        added.push_back(std::move(s));
    }
    // The session's own order, top to bottom, not the planner's.
    std::stable_sort(added.begin(), added.end(), [&at](const Step& a, const Step& b) {
        return step_order(at, a.wire.members) < step_order(at, b.wire.members);
    });
    for (Step& s : added) steps_.push_back(std::move(s));
}

void MixAssistantModel::on_reply(const CommandOutcome& reply) {
    if (reply.command == api::kCommandProposeMixPlan && reply.seq == propose_seq_ &&
        propose_seq_ != 0)
        handle_propose(reply);
    else if (reply.command == api::kCommandApplyMixPlan && reply.seq == apply_seq_ &&
             apply_seq_ != 0)
        handle_apply(reply);
}

void MixAssistantModel::handle_propose(const CommandOutcome& reply) {
    propose_seq_ = 0;
    native_pending_ = false;
    if (reply.result != DispatchResult::Ok) {
        native_note_ = QString::fromStdString(
            reply.message.empty() ? dispatch_result_text(reply.result) : reply.message);
        emit changed();
        return;
    }
    api::MixPlanReply plan;
    std::string why;
    if (!api::decode_mix_plan_reply(reply.message, plan, why)) {
        // Refused whole: a half-read plan would be a plan nobody wrote.
        native_note_ = QString::fromStdString("The engine's plan was refused: " + why);
        emit changed();
        return;
    }
    add_steps(assistant::Source::Native, plan.steps, plan.base_revision);
    // Native steps first in the list, whichever answer came first.
    std::stable_partition(steps_.begin(), steps_.end(), [](const Step& s) {
        return s.source == assistant::Source::Native;
    });
    if (plan.steps.empty())
        native_note_ = QStringLiteral("Native planners found nothing to change for this scope.");
    emit changed();
}

void MixAssistantModel::setChecked(const QString& key, bool checked) {
    if (stale_) return;
    for (Step& s : steps_) {
        if (key_of(s.source, s.wire.id) != key || s.checked == checked) continue;
        s.checked = checked;
        emit changed();
        return;
    }
}

void MixAssistantModel::apply() {
    if (!canApply()) return;
    api::MixPlanApply request;
    int steps = 0;
    bool mixed = false;
    for (const Step& s : steps_) {
        if (!s.checked) continue;
        if (steps > 0 && s.revision != request.base_revision) mixed = true;
        request.base_revision = s.revision;
        for (const std::string& m : s.wire.members) request.members.push_back(m);
        ++steps;
    }
    // Two answers taken on different sessions cannot be one undo step.
    if (mixed) {
        stale_ = true;
        hold(api::kMixPlanStale, "caution");
        emit changed();
        return;
    }
    if (request.members.size() > api::kMaxMixPlanMembers) {
        hold("Too many changes are checked for one undo step; uncheck some.", "alarm");
        emit changed();
        return;
    }
    held_.clear();
    applying_report_.clear();
    if (hooks_.snapshot) applying_report_ = build_applied_report(hooks_.snapshot(), request.members);
    applying_ = true;
    apply_seq_ = hooks_.send(api::kCommandApplyMixPlan, api::encode_mix_plan_apply(request));
    if (apply_seq_ == 0) {
        applying_ = false;
        hold("The request to the engine was not sent.", "alarm");
    }
    emit changed();
}

void MixAssistantModel::handle_apply(const CommandOutcome& reply) {
    apply_seq_ = 0;
    applying_ = false;
    if (reply.result == DispatchResult::Ok) {
        // The revision moved: keeping the list would invite a second Apply
        // against a stale base.
        const int applied = checkedCount();
        steps_.clear();
        native_note_.clear();
        claude_group_ = false;
        claude_line_.clear();
        claude_detail_.clear();
        analysing_ = 0;
        applied_ = std::move(applying_report_);
        hold("Applied " + steps_word(applied).toStdString() +
                 ". Undo: Edit > Undo Mix Assistant",
             "secondary");
    } else if (reply.message == api::kMixPlanStale) {
        stale_ = true;
        hold(api::kMixPlanStale, "caution");
    } else {
        hold(reply.message.empty() ? dispatch_result_text(reply.result) : reply.message, "alarm");
    }
    emit changed();
}

void MixAssistantModel::cancel() {
    if (!busy()) {
        setOpen(false);
        return;
    }
    // An Apply already sent cannot be taken back, and dropping its answer
    // would leave the operator guessing whether it happened: it is waited for.
    if (applying_) return;
    // A late answer to a dropped request is ignored by its seq or ticket.
    drop_requests();
    emit changed();
}

void MixAssistantModel::cancelClaude() {
    if (!claude_pending_) return;
    features_.forget(features_seq_);
    features_seq_ = 0;
    runner_.cancel();
    claude_ticket_ = 0;
    claude_pending_ = false;
    // The operator chose it: no group and no line (S11).
    claude_group_ = false;
    claude_line_.clear();
    claude_detail_.clear();
    emit changed();
}

}  // namespace sonora::ui
