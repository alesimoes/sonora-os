// SPDX-License-Identifier: GPL-3.0-or-later
//
// Qt face of the Mix Agent panel (ai.agent_protocol, slice U1). Wraps
// ui_agent::AgentPanelModel: the QML reads `view` and calls the invokables;
// every decision, string and enabled flag is the model's. The panel is the
// operator's client: its approve and reject are the commands the engine
// refuses from the agent (kAgentOperatorOnly). It runs on the interface
// thread and never touches the audio thread.
//
// A refusal the operator must see is `view.notice`, held until dismissed or
// the state changes, never the shell's 2.5 s status line. The model follows the
// engine whether the window is open or not: closing it only hides it.
#pragma once

#include <QObject>
#include <QString>
#include <QVariantMap>
#include <functional>

#include "agent_ui_relay.h"
#include "sonora/ui_agent/agent_panel_model.h"

class QQmlContext;

namespace sonora::ui {

class ControlAdapter;

class AgentPanelController : public QObject, private ui_agent::AgentLink {
    Q_OBJECT
    Q_PROPERTY(QVariantMap view READ view NOTIFY changed)
    Q_PROPERTY(bool open READ isOpen NOTIFY openChanged)

public:
    // Sends one of the operator's agent.* commands; the reply comes back
    // through onReply(). Null in a panel with no engine behind it.
    using Sender = std::function<void(const std::string& command, const std::string& argument)>;

    explicit AgentPanelController(QObject* parent = nullptr);

    QVariantMap view() const;
    bool isOpen() const { return open_; }

    void setSender(Sender s) { sender_ = std::move(s); }
    void setStopper(ui_agent::AgentPanelModel::Stopper s) { model_.set_stopper(std::move(s)); }
    // Whether this engine's launch configuration grants the Full profile.
    void setFullGranted(bool granted);
    // Whether the engine has agent.choice, then asks it for the one in force.
    void setChoiceSupported(bool supported);
    ui_agent::AgentLaunch launch() const { return model_.launch(); }

    void onEvent(const api::EngineEvent& e);
    void onReply(const std::string& command, bool ok, const std::string& message);

    Q_INVOKABLE void toggleOpen();
    Q_INVOKABLE void setReview(bool review);
    Q_INVOKABLE void requestProfile(const QString& word);   // "careful" or "full"
    Q_INVOKABLE void approve(bool confirmed);
    Q_INVOKABLE void reject();
    Q_INVOKABLE void stop();
    Q_INVOKABLE void dismissNotice();

signals:
    void changed();
    void openChanged();

private:
    void send(const std::string& command, const std::string& argument) override;

    ui_agent::AgentPanelModel model_;
    Sender sender_;
    bool open_ = false;
};

// Wires the controller to the engine link and, only where the engine
// announces "agent.control", puts it in the QML context as `mixAgent` (the
// Setup menu and AiWindows read it there, so Main.qml is not touched; an
// engine without the capability gets no entry that would lie). Whether
// the launch grants Full comes with the engine's answer to agent.choice.
void attach_agent_panel(QQmlContext* context, AgentPanelController& panel, ControlAdapter& engine);
// ADR-0380 U2: the engine's InterfaceCommand events run through `run` (the
// shell's invokeWith), queued on `context`'s thread after the poll.
void attach_agent_ui_relay(ControlAdapter& engine, QObject* context, RunInterfaceCommand run);

}  // namespace sonora::ui
