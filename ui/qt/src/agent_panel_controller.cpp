// SPDX-License-Identifier: GPL-3.0-or-later
#include "agent_panel_controller.h"

#include <QQmlContext>
#include <QStringList>
#include <QVariantList>
#include <algorithm>

#include "control_adapter.h"

namespace sonora::ui {

namespace {

QString q(const std::string& s) { return QString::fromStdString(s); }

QStringList list(const std::vector<std::string>& v) {
    QStringList out;
    for (const std::string& s : v) out << q(s);
    return out;
}

QVariantMap map_view(const ui_agent::AgentView& v) {
    QVariantMap m;
    m["status"] = q(v.status);
    m["connected"] = v.connected;
    m["phase"] = q(v.phase);
    m["mode"] = q(v.mode);
    m["profile"] = q(v.profile);
    m["budget"] = q(v.budget);
    m["fullSelectable"] = v.full_selectable;
    m["fullChosen"] = v.full_chosen;
    m["reviewChosen"] = v.review_chosen;
    m["choosersEnabled"] = v.choosers_enabled;
    m["profileNote"] = q(v.profile_note);
    m["canStop"] = v.can_stop;
    m["canApprove"] = v.can_approve;
    m["canReject"] = v.can_reject;
    m["notice"] = q(v.notice);
    m["result"] = q(v.result);
    m["diff"] = list(v.diff);
    m["destructive"] = list(v.destructive);
    m["destructiveText"] = q(v.destructive_text);
    m["needsConfirm"] = v.needs_confirm;
    m["approveLabel"] = q(v.approve_label);
    QVariantList audit;
    for (const ui_agent::AuditRow& r : v.audit) {
        QVariantMap row;
        row["seq"] = static_cast<qulonglong>(r.seq);
        row["verdict"] = q(r.verdict);
        row["tool"] = q(r.tool);
        row["reason"] = q(r.reason);
        row["text"] = q(r.text);
        row["refused"] = r.refused;
        audit << row;
    }
    m["audit"] = audit;
    return m;
}

}  // namespace

AgentPanelController::AgentPanelController(QObject* parent) : QObject(parent) {
    model_.set_link(this);
    model_.open();
}

QVariantMap AgentPanelController::view() const { return map_view(model_.view()); }

void AgentPanelController::send(const std::string& command, const std::string& argument) {
    if (sender_) {
        sender_(command, argument);
    } else {
        // No engine behind the panel: say so rather than do nothing.
        model_.on_reply(command, false, "The engine is not connected.");
        emit changed();
    }
}

void AgentPanelController::setFullGranted(bool granted) {
    model_.set_full_granted(granted);
    emit changed();
}

void AgentPanelController::setChoiceSupported(bool supported) {
    model_.set_choice_supported(supported);
    model_.query_choice();
    emit changed();
}

void AgentPanelController::onEvent(const api::EngineEvent& e) {
    model_.on_event(e);
    emit changed();
}

void AgentPanelController::onReply(const std::string& command, bool ok, const std::string& message) {
    model_.on_reply(command, ok, message);
    emit changed();
}

void AgentPanelController::toggleOpen() {
    open_ = !open_;
    emit openChanged();
    emit changed();
}

void AgentPanelController::setReview(bool review) {
    model_.set_review(review);
    emit changed();
}

void AgentPanelController::requestProfile(const QString& word) {
    model_.request_profile(word == QLatin1String("full") ? api::AgentProfile::Full
                                                         : api::AgentProfile::Careful);
    emit changed();
}

void AgentPanelController::approve(bool confirmed) {
    model_.approve(confirmed);
    emit changed();
}

void AgentPanelController::reject() {
    model_.reject();
    emit changed();
}

void AgentPanelController::stop() {
    model_.stop();
    emit changed();
}

void AgentPanelController::dismissNotice() {
    model_.dismiss_notice();
    emit changed();
}

void attach_agent_panel(QQmlContext* context, AgentPanelController& panel, ControlAdapter& engine) {
    const auto& caps = engine.info().capabilities;
    if (std::find(caps.begin(), caps.end(), api::kCapabilityAgentControl) == caps.end()) return;
    panel.setSender([&engine](const std::string& command, const std::string& argument) {
        CommandContext ctx;
        ctx.argument = argument;
        engine.send(command, ctx);
    });
    engine.setAgentSink([&panel](const api::EngineEvent& e) { panel.onEvent(e); });
    engine.setAgentReplySink([&panel](const std::string& command, bool ok, const std::string& message) {
        panel.onReply(command, ok, message);
    });
    const auto& implemented = engine.info().implemented_commands;
    panel.setChoiceSupported(std::find(implemented.begin(), implemented.end(),
                                       api::kCommandAgentChoice) != implemented.end());
    context->setContextProperty(QStringLiteral("mixAgent"), &panel);
}

void attach_agent_ui_relay(ControlAdapter& engine, QObject* context, RunInterfaceCommand run) {
    engine.setInterfaceCommandSink(interface_command_sink(
        std::move(run), [context](std::function<void()> work) {
            QMetaObject::invokeMethod(context, std::move(work), Qt::QueuedConnection);
        }));
}

}  // namespace sonora::ui
