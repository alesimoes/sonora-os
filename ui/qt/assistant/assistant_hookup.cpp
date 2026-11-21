// SPDX-License-Identifier: GPL-3.0-or-later
#include "assistant_hookup.h"

#include <QDir>
#include <QFileInfo>
#include <QQmlContext>
#include <algorithm>

#include "control_adapter.h"
#include "session_model.h"
#include "shell_model.h"
#include "sonora/api/mix_assist.h"

#ifdef SONORA_UI_ASSISTANT_NET
#include "file_key_store.h"
#include "socket_transport.h"
#endif

namespace sonora::ui {
namespace {

std::unique_ptr<assistant::KeyStore> make_key_store() {
#ifdef SONORA_UI_ASSISTANT_NET
    return std::make_unique<assistant::FileKeyStore>(default_assistant_key_file().toStdString());
#else
    // No file store where there is no network code (the portable build): a key
    // held for this run only, never written anywhere.
    return std::make_unique<assistant::MemoryKeyStore>();
#endif
}

TransportFactory make_transport_factory() {
#ifdef SONORA_UI_ASSISTANT_NET
    return []() -> std::unique_ptr<assistant::HttpTransport> {
        assistant::TransportConfig cfg;
        // Fixed (ADR-0307 §6): no setting, no other provider.
        cfg.url = "https://api.anthropic.com/v1/messages";
        cfg.timeout_ms = 30000;
        return std::make_unique<assistant::SocketTransport>(std::move(cfg));
    };
#else
    return {};
#endif
}

}  // namespace

AssistantDeps default_assistant_deps() {
    return AssistantDeps{std::make_unique<QSettingsAssistantPrefs>(), make_key_store(),
                         make_transport_factory()};
}

AssistantUi::AssistantUi(ControlAdapter& engine, SessionModel& session, ShellModel& shell,
                         AssistantDeps deps)
    : engine_(engine),
      shell_(shell),
      prefs_(std::move(deps.prefs)),
      keys_(std::move(deps.keys)),
      runner_(*prefs_, *keys_, std::move(deps.transport)),
      features_([this]() -> std::uint64_t {
          CommandContext ctx;
          return engine_.send(api::kCommandMixFeatures, ctx);
      }),
      window_(
          MixAssistantModel::Hooks{
              [this](const std::string& command, const std::string& argument) -> std::uint64_t {
                  CommandContext ctx;
                  ctx.argument = argument;
                  return engine_.send(command, ctx);
              },
              [this]() {
                  const auto& caps = engine_.info().capabilities;
                  return std::find(caps.begin(), caps.end(), api::kCapabilityMixAssist) !=
                         caps.end();
              },
              [&session]() { return session.controller().snapshot(); }},
          runner_, features_),
      page_(
          AssistantSettingsModel::Hooks{
              []() {
                  const QString file = default_assistant_key_file();
                  QDir().mkpath(QFileInfo(file).absolutePath());
              },
              [this]() { return window_.intent().toStdString(); }},
          runner_, features_) {
    shell_.setReplyHook(api::kCommandProposeMixPlan,
                        [this](const CommandOutcome& r) { window_.on_reply(r); });
    shell_.setReplyHook(api::kCommandApplyMixPlan,
                        [this](const CommandOutcome& r) { window_.on_reply(r); });
    shell_.setReplyHook(api::kCommandMixFeatures,
                        [this](const CommandOutcome& r) { features_.on_reply(r); });
    // Per-session state resets when a session opens.
    QObject::connect(&session, &SessionModel::sessionOpened, &window_, &MixAssistantModel::reset);
    QObject::connect(&session, &SessionModel::sessionOpened, &page_, [this] {
        page_.reset();
        runner_.forget_last();
    });
}

AssistantUi::~AssistantUi() {
    shell_.clearReplyHook(api::kCommandProposeMixPlan);
    shell_.clearReplyHook(api::kCommandApplyMixPlan);
    shell_.clearReplyHook(api::kCommandMixFeatures);
}

void AssistantUi::expose(QQmlContext* context) {
    context->setContextProperty(QStringLiteral("mixAssistant"), &window_);
    context->setContextProperty(QStringLiteral("assistantSettings"), &page_);
}

}  // namespace sonora::ui
