// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Mix Assistant window and Settings > Assistant in the real QML, over
// FakeEngine's wire and a FakeTransport (claude.assistant, slices U2 and U3):
// Setup > Mix Assistant opens the window; Suggest shows the native steps badged
// and says why Claude is off; Apply sends the checked members and the list
// clears; Preferences has the Assistant tab with the switch off and the key
// masked. Nothing opens a socket; the screens never touch the operator's
// settings or key file.
#include <QGuiApplication>
#include <QQuickItem>
#include <QQuickView>
#include <QTest>
#include <chrono>
#include <cstdio>
#include <memory>
#include <string>

#include "assistant_hookup.h"
#include "assistant_rig.h"
#include "control_adapter.h"
#include "key_router.h"
#include "peak_source.h"
#include "qt_keys.h"
#include "register_types.h"
#include "session_model.h"
#include "shell_model.h"
#include "sonora/api/fake_engine.h"
#include "sonora/assistant/fake_claude_engine.h"
#include "sonora/assistant/key_store.h"
#include "timeline_document.h"

using namespace sonora;
using namespace sonora::ui;
using namespace assistant_rig;

namespace {

int failures = 0;

constexpr uint32_t kRate = 48000;

QQuickItem* named(QQuickItem* item, const QString& name) {
    if (item->objectName() == name) return item;
    for (QQuickItem* c : item->childItems()) {
        if (QQuickItem* f = named(c, name)) return f;
    }
    return nullptr;
}

void click(QQuickView& view, QQuickItem* item) {
    QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier,
                      item->mapToScene(QPointF(item->width() / 2, item->height() / 2)).toPoint());
}

QString text_of(QQuickItem* root, const char* name) {
    QQuickItem* item = named(root, QString::fromLatin1(name));
    return item != nullptr ? item->property("text").toString() : QStringLiteral("<missing>");
}

// The native plan for the first track of the session the window shows.
api::MixPlanReply plan_for(const model::Snapshot& at) {
    const model::Id track = at.edit->tracks[0]->id;
    model::TrackMix m;
    m.track = track;
    if (const model::TrackMix* held = at.mix.find(track)) m = *held;
    m.gain_db = -6.0f;
    std::string bytes;
    std::string err;
    model::encode_operation(model::Operation(model::SetMix{m}), bytes, err);
    api::MixPlanReply plan;
    plan.base_revision = at.revision;
    plan.steps.push_back({"gain.1", "Trim " + at.edit->tracks[0]->name, "It is the loudest.", {bytes}});
    return plan;
}

int test_views() {
    api::testing::FakeEngine::Config cfg;
    cfg.tracks = 4;
    cfg.capabilities.push_back(api::kCapabilityMixAssist);
    api::testing::FakeEngine fake(cfg);
    ControlAdapter engine(fake);
    std::string err;
    CHECK(engine.connect(err));

    KeyMap map;
    CHECK(KeyMap::load_file(std::string(SONORA_KEYMAP_DIR) + "/protools.json", map, err));
    ModelDocument doc(make_empty_session(4, kRate));
    SyntheticPeakSource peaks(kRate, 120.0);
    SessionModel session(doc, peaks, true);
    KeyRouter router(map, engine.info().implemented_commands,
                     [&engine](const std::string& c, const CommandContext& ctx) {
                         return engine.send(c, ctx);
                     });
    session.installCommands(router.local());
    router.prepare(qt_device_chords(true));
    ShellModel model(engine, router);
    model.tick();

    fake.set_mix_plan(plan_for(session.controller().snapshot()));

    assistant::FakeTransport transport;
    // The operator's Claude Code, scripted: logged out until the test says so.
    auto fake_claude = std::make_unique<assistant::FakeClaudeEngine>();
    assistant::FakeClaudeEngine* claude = fake_claude.get();
    assistant::EngineStatus out;
    out.installed = true;
    out.version = "2.1.300";
    out.reason = assistant::Unavailable::NotLoggedIn;
    claude->set_status(out);
    AssistantDeps deps{std::make_unique<MemoryAssistantPrefs>(),
                       std::make_unique<assistant::MemoryKeyStore>(),
                       [&transport](const std::string&) -> std::unique_ptr<assistant::HttpTransport> {
                           return std::make_unique<Forward>(transport);
                       },
                       std::move(fake_claude)};
    AssistantUi ui(engine, session, model, std::move(deps));

    QQuickView view;
    view.resize(1280, 720);
    ui.expose(view.rootContext());
    view.setInitialProperties({{QStringLiteral("shell"), QVariant::fromValue(&model)},
                               {QStringLiteral("session"), QVariant::fromValue(&session)}});
    view.setSource(QUrl(QStringLiteral("qrc:/sonora/qml/Main.qml")));
    for (const auto& e : view.errors()) std::fprintf(stderr, "%s\n", qPrintable(e.toString()));
    CHECK(view.status() == QQuickView::Ready);
    view.show();
    CHECK(QTest::qWaitForWindowExposed(&view));
    QQuickItem* root = view.rootObject();

    // --- Setup > Mix Assistant opens the window ---
    QQuickItem* win = named(root, QStringLiteral("mixAssistantWindow"));
    CHECK(win != nullptr && !win->isVisible());
    click(view, named(root, QStringLiteral("setupMenuButton")));
    QQuickItem* entry = named(root, QStringLiteral("setupMixAssistant"));
    CHECK(entry != nullptr && QTest::qWaitFor([&]() { return entry->isVisible(); }));
    click(view, entry);
    CHECK(ui.window().open() && win->isVisible());
    CHECK(text_of(win, "assistantStatus") == QStringLiteral("Native planners run on this machine."));
    CHECK(text_of(win, "assistantCount") == QStringLiteral("0 of 0 steps checked"));

    // --- Suggest: native steps, badged; Claude is off, and says so ---
    click(view, named(win, QStringLiteral("assistantSuggest")));
    CHECK(QTest::qWaitFor(
        [&]() {
            model.tick();
            return named(win, QStringLiteral("assistantStep_n:gain.1")) != nullptr;
        },
        std::chrono::seconds(20)));
    view.grabWindow();
    CHECK(named(win, QStringLiteral("assistantBadge_n:gain.1")) != nullptr);
    CHECK(text_of(win, "assistantTitle_n:gain.1").startsWith(QStringLiteral("Trim ")));
    CHECK(named(win, QStringLiteral("assistantRow_n:gain.1_0")) != nullptr);
    CHECK(text_of(win, "assistantClaudeLine") == QStringLiteral("Claude is off (Settings)"));
    CHECK(named(win, QStringLiteral("assistantClaudeGroup")) != nullptr &&
          !named(win, QStringLiteral("assistantClaudeGroup"))->isVisible());
    CHECK(text_of(win, "assistantCount") == QStringLiteral("1 of 1 step checked"));
    CHECK(transport.calls() == 0);   // off: no connection

    // --- Apply: one press, the checked members, the list cleared ---
    click(view, named(win, QStringLiteral("assistantApply")));
    CHECK(QTest::qWaitFor(
        [&]() {
            model.tick();
            return fake.mix_plan_applied().size() == 1 && !ui.window().busy();
        },
        std::chrono::seconds(20)));
    CHECK(fake.mix_plan_applied()[0].members.size() == 1);
    CHECK(text_of(win, "assistantStatus") ==
          QStringLiteral("Applied 1 step. Undo: Edit > Undo Mix Assistant"));
    CHECK(named(win, QStringLiteral("assistantStep_n:gain.1")) == nullptr ||
          !named(win, QStringLiteral("assistantStep_n:gain.1"))->isVisible());

    // --- the close button closes it ---
    click(view, named(win, QStringLiteral("assistantClose")));
    CHECK(!ui.window().open() && !win->isVisible());

    // --- Preferences has the Assistant tab: off, no key ---
    click(view, named(root, QStringLiteral("setupMenuButton")));
    QQuickItem* prefs = named(root, QStringLiteral("setupPreferences"));
    CHECK(QTest::qWaitFor([&]() { return prefs->isVisible(); }));
    click(view, prefs);
    QQuickItem* pwin = named(root, QStringLiteral("preferencesWindow"));
    CHECK(pwin != nullptr && pwin->isVisible());
    click(view, named(pwin, QStringLiteral("prefTab_assistant")));
    view.grabWindow();
    QQuickItem* page = named(pwin, QStringLiteral("prefTab_assistant_page"));
    CHECK(page != nullptr && page->isVisible());
    CHECK(named(pwin, QStringLiteral("prefTab_audio_page")) != nullptr &&
          !named(pwin, QStringLiteral("prefTab_audio_page"))->isVisible());
    CHECK(text_of(pwin, "assistantKeyText") == QStringLiteral("no key stored"));
    CHECK(text_of(pwin, "assistantOffLine") == QStringLiteral("Claude is off (Settings)"));
    CHECK(text_of(pwin, "assistantSwitchLabel").contains(QStringLiteral("never audio")));
    CHECK(!ui.page().enabled());

    // The Claude Code row: probed when the page opens, off the UI thread; the
    // help says what to do; Re-check asks again and the row follows.
    CHECK(QTest::qWaitFor(
        [&]() { return text_of(pwin, "claudeStateText") == QStringLiteral("Not logged in"); },
        std::chrono::seconds(20)));
    CHECK(text_of(pwin, "claudeHelpText").contains(QStringLiteral("Run `claude` in a terminal and log in")));
    CHECK(claude->probes() == 1);
    assistant::EngineStatus ready;
    ready.installed = true;
    ready.version = "2.1.300";
    ready.logged_in = true;
    ready.reason = assistant::Unavailable::None;
    claude->set_status(ready);
    click(view, named(pwin, QStringLiteral("claudeRecheck")));
    CHECK(QTest::qWaitFor(
        [&]() { return text_of(pwin, "claudeStateText") == QStringLiteral("Available"); },
        std::chrono::seconds(20)));
    CHECK(claude->probes() == 2);

    // The switch is the one thing that makes a request: flipping it is saved.
    click(view, named(pwin, QStringLiteral("assistantSwitch")));
    CHECK(ui.page().enabled());
    CHECK(text_of(pwin, "assistantKeyLine") == QStringLiteral("Claude: no API key stored"));
    CHECK(ui.page().replaceKey(QStringLiteral("sk-test-0123456789abcdef")));
    CHECK(text_of(pwin, "assistantKeyText") == QStringLiteral("sk-...cdef"));
    click(view, named(pwin, QStringLiteral("assistantReplace")));
    QQuickItem* input = named(pwin, QStringLiteral("assistantKeyInput"));
    CHECK(input != nullptr && input->isVisible());
    click(view, named(pwin, QStringLiteral("assistantRemove")));
    CHECK(text_of(pwin, "assistantKeyText") == QStringLiteral("no key stored"));

    // "What is sent": a dry run through the engine, key excluded.
    fake.set_mix_features(features(session.controller().snapshot()));
    click(view, named(pwin, QStringLiteral("assistantSentButton")));
    CHECK(QTest::qWaitFor(
        [&]() {
            model.tick();
            return !ui.page().sheetBusy();
        },
        std::chrono::seconds(20)));
    view.grabWindow();
    // The fake's features are the rig session's, not this one's: they read as
    // a bundle either way, and the sheet shows a size and no key.
    CHECK(ui.page().sheetOpen() && text_of(pwin, "assistantSheetSize").contains(QStringLiteral("KiB of 64 KiB")));
    CHECK(transport.calls() == 0);
    return failures == 0 ? 0 : 1;
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    register_types();
    test_views();
    if (failures == 0) std::printf("test_ui_assistant_views: all passed\n");
    return failures == 0 ? 0 : 1;
}
