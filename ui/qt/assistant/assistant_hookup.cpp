// SPDX-License-Identifier: GPL-3.0-or-later
#include "assistant_hookup.h"

#include <QQmlContext>
#include <algorithm>

#include "assistant_prefs_qt.h"
#include "control_adapter.h"
#include "online_refs_prefs_qt.h"
#include "session_model.h"
#include "shell_model.h"
#include "sonora/api/mix_assist.h"

#ifdef SONORA_UI_ASSISTANT_NET
#include "file_key_store.h"
#include "messages_api.h"
#endif

namespace sonora::ui {
namespace {

std::unique_ptr<assistant::KeyStore> make_key_store() {
#ifdef SONORA_UI_ASSISTANT_NET
    // $XDG_CONFIG_HOME/sonora/assistant.key, made owner-only by the store.
    return std::make_unique<assistant::FileKeyStore>(assistant::default_key_path());
#else
    // No file store where there is no network code (the portable build): a key
    // held for this run only, never written anywhere.
    return std::make_unique<assistant::MemoryKeyStore>();
#endif
}

TransportFactory make_transport_factory() {
#ifdef SONORA_UI_ASSISTANT_NET
    return [](const std::string& model) -> std::unique_ptr<assistant::HttpTransport> {
        // The Messages API at the fixed endpoint over verified TLS, 30 s, no
        // retry (ADR-0307 §6): no setting but the model, no other provider.
        // No log sink: nothing about a request is written anywhere.
        return assistant::make_claude_transport(model, {});
    };
#else
    return {};
#endif
}

}  // namespace

AssistantDeps default_assistant_deps() {
    return AssistantDeps{std::make_unique<QSettingsAssistantPrefs>(), make_key_store(),
                         make_transport_factory(), nullptr,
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
    context->setContextProperty(QStringLiteral("refxPanel"), &refx_);
    context->setContextProperty(QStringLiteral("onlineRefs"), &online_);
}

}  // namespace sonora::ui
