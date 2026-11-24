// SPDX-License-Identifier: GPL-3.0-or-later
#include "assistant_hookup.h"

#include <QQmlContext>
#include <algorithm>

#include "assistant_prefs_qt.h"
#include "control_adapter.h"
#include "local_claude.h"
#include "online_refs_prefs_qt.h"
#include "session_model.h"
#include "shell_model.h"
#include "sonora/api/mix_assist.h"

namespace sonora::ui {

// No key file and no transport: the API client is gone (ADR-0332). The runner
// still holds the seams until the local engine replaces them, so it gets a
// key store that is always empty and no transport factory.
AssistantDeps default_assistant_deps() {
    return AssistantDeps{std::make_unique<QSettingsAssistantPrefs>(),
                         std::make_unique<assistant::MemoryKeyStore>(), TransportFactory{},
                         make_local_claude_engine(), nullptr,
                         std::make_unique<QSettingsOnlineRefsPrefs>(), nullptr,
                         make_json_references_store(default_references_file().toStdString()),
                         make_online_refs_env(default_online_refs_base())};
}

AssistantUi::AssistantUi(ControlAdapter& engine, SessionModel& session, ShellModel& shell,
                         AssistantDeps deps)
    : engine_(engine),
      shell_(shell),
      prefs_(std::move(deps.prefs)),
      keys_(std::move(deps.keys)),
      claude_(std::move(deps.claude)),
      claude_status_(claude_ ? std::make_unique<ClaudeStatusModel>(*claude_, probe_jobs_) : nullptr),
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
              [this]() { return window_.intent().toStdString(); }},
          runner_, features_),
      refx_(
          RefxPanelModel::Hooks{[this](const std::string& tag, std::string& said) {
              return window_.use_reference_style(tag, said);
          }},
          deps.refx ? std::move(deps.refx) : std::make_unique<UnavailableRefxSource>()),
      online_prefs_(deps.online_prefs ? std::move(deps.online_prefs)
                                      : std::make_unique<MemoryOnlineRefsPrefs>()),
      library_(deps.library ? std::move(deps.library) : std::make_unique<MemoryReferencesStore>()),
      online_(*online_prefs_, deps.online_factory, *library_, refx_, std::move(deps.online_env)) {
    online_.clean_leftovers();
    window_.setClaudeStatus(claude_status_.get());
    window_.setRefx(&refx_);
    shell_.setReplyHook(api::kCommandProposeMixPlan,
                        [this](const CommandOutcome& r) { window_.on_reply(r); });
    shell_.setReplyHook(api::kCommandApplyMixPlan,
                        [this](const CommandOutcome& r) { window_.on_reply(r); });
    shell_.setReplyHook(api::kCommandMixFeatures,
                        [this](const CommandOutcome& r) { features_.on_reply(r); });
    // Per-session state resets when a session opens.
    QObject::connect(&session, &SessionModel::sessionOpened, &window_, &MixAssistantModel::reset);
    QObject::connect(&session, &SessionModel::sessionOpened, &refx_, [this] {
        refx_.reset();
        online_.reset();
        window_.forget_reference_style();
    });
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
    if (claude_status_)
        context->setContextProperty(QStringLiteral("claudeStatus"), claude_status_.get());
    context->setContextProperty(QStringLiteral("refxPanel"), &refx_);
    context->setContextProperty(QStringLiteral("onlineRefs"), &online_);
}

}  // namespace sonora::ui
