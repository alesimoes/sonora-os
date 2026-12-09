// SPDX-License-Identifier: GPL-3.0-or-later
//
// Builds the Claude layer's interface side and connects it to the engine link,
// the shell's reply stream and the session: the runner with its key file and
// network transport, the Mix Assistant window's model and the Settings page's.
// main.cpp only constructs this and hands the models to QML.
#pragma once

#include <QString>
#include <memory>

#include "assistant_prefs_qt.h"
#include "claude_status.h"
#include "assistant_runner.h"
#include "features_source.h"
#include "mix_assistant_model.h"
#include "refx_panel_model.h"
#include "refx_source.h"
#include "assistant_page.h"
#include "sonora/assistant/claude_cli_engine.h"
#include "sonora/assistant/claude_engine.h"
#include "sonora/assistant/key_store.h"

class QQmlContext;

namespace sonora::ui {

class ControlAdapter;
class SessionModel;
class ShellModel;

// What the layer reads and calls outside the process: where its settings and key
// live and how the network is reached. The app's are the defaults; a test passes
// memory stores and a fake transport, so it never touches the operator's files.
struct AssistantDeps {
    std::unique_ptr<AssistantPrefsStore> prefs;
    std::unique_ptr<assistant::KeyStore> keys;
    TransportFactory transport;
    // The operator's own Claude Code (ADR-0332). Null: no status row, and the
    // Mix Assistant does not consult one (a test that never probes).
    std::unique_ptr<assistant::ClaudeEngine> claude;
    // The reference analysis; null: the panel says it is not installed. The
    // engine slice binds the real one (see refx_source.h).
    std::unique_ptr<RefxSource> refx;
};

// QSettings, the key file and the one network transport of this build.
AssistantDeps default_assistant_deps();

class AssistantUi {
public:
    AssistantUi(ControlAdapter& engine, SessionModel& session, ShellModel& shell,
                AssistantDeps deps = default_assistant_deps());
    ~AssistantUi();
    AssistantUi(const AssistantUi&) = delete;
    AssistantUi& operator=(const AssistantUi&) = delete;

    // Context properties `mixAssistant`, `assistantSettings`, and `refxPanel`.
    void expose(QQmlContext* context);

    // Null when the deps carried no Claude engine.
    ClaudeStatusModel* claudeStatus() { return claude_status_.get(); }
    MixAssistantModel& window() { return window_; }
    AssistantSettingsModel& page() { return page_; }
    RefxPanelModel& refx() { return refx_; }

private:
    ControlAdapter& engine_;
    ShellModel& shell_;
    std::unique_ptr<AssistantPrefsStore> prefs_;
    std::unique_ptr<assistant::KeyStore> keys_;
    // Destruction order matters: the status model first, then the probe
    // runner (joins its workers), then the engine they call.
    std::unique_ptr<assistant::ClaudeEngine> claude_;
    assistant::ThreadJobRunner probe_jobs_;
    std::unique_ptr<ClaudeStatusModel> claude_status_;
    AssistantRunner runner_;
    FeaturesSource features_;
    MixAssistantModel window_;
    AssistantSettingsModel page_;
    RefxPanelModel refx_;
};

}  // namespace sonora::ui
