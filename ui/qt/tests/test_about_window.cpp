// SPDX-License-Identifier: GPL-3.0-or-later
//
// Setup > About Sonora (ADR-0343), in the real QML over FakeEngine's wire:
// the menu opens it; the interface's own version comes from common/version
// and the engine's from about.get; builds that differ show the restart
// notice; an engine without the "about" capability, or one answering
// UnknownCommand, reads "unknown" with the protocol from Hello; the licence
// text is the GPL's.
#include <QGuiApplication>
#include <QQuickItem>
#include <QQuickView>
#include <QTest>
#include <algorithm>
#include <cstdio>
#include <string>

#include "about_model.h"
#include "control_adapter.h"
#include "key_router.h"
#include "peak_source.h"
#include "qt_keys.h"
#include "register_types.h"
#include "session_model.h"
#include "shell_model.h"
#include "sonora/api/about.h"
#include "sonora/api/fake_engine.h"
#include "sonora/version.h"
#include "timeline_document.h"

using namespace sonora;
using namespace sonora::ui;
using namespace sonora::ui::model;

#define CHECK(cond)                                                      \
    do {                                                                 \
        if (!(cond)) {                                                   \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, \
                         #cond);                                         \
            return 1;                                                    \
        }                                                                \
    } while (0)

namespace {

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

const QString kUnknown = QStringLiteral("unknown");

// The window over a FakeEngine with `with_about` deciding the capability.
int run_window(bool with_about) {
    api::testing::FakeEngine::Config cfg;
    cfg.tracks = 2;
    if (!with_about) {
        auto& caps = cfg.capabilities;
        caps.erase(std::remove(caps.begin(), caps.end(), std::string(api::kCapabilityAbout)), caps.end());
    }
    api::testing::FakeEngine fake(cfg);
    ControlAdapter engine(fake);
    std::string err;
    CHECK(engine.connect(err));

    KeyMap map;
    CHECK(KeyMap::load_file(std::string(SONORA_KEYMAP_DIR) + "/protools.json", map, err));
    ModelDocument doc(make_empty_session(2, kRate));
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

    QQuickView view;
    view.resize(1280, 720);
    view.setInitialProperties({{QStringLiteral("shell"), QVariant::fromValue(&model)},
                               {QStringLiteral("session"), QVariant::fromValue(&session)}});
    view.setSource(QUrl(QStringLiteral("qrc:/sonora/qml/Main.qml")));
    for (const auto& e : view.errors()) std::fprintf(stderr, "%s\n", qPrintable(e.toString()));
    CHECK(view.status() == QQuickView::Ready);
    QQuickItem* root = view.rootObject();
    AboutHost host(root, model);
    AboutModel& about = host.model();
    view.show();
    CHECK(QTest::qWaitForWindowExposed(&view));

    QQuickItem* win = named(root, QStringLiteral("aboutWindow"));
    CHECK(win != nullptr && !win->isVisible());
    click(view, named(root, QStringLiteral("setupMenuButton")));
    QQuickItem* item = named(root, QStringLiteral("setupAbout"));
    CHECK(item != nullptr);
    CHECK(QTest::qWaitFor([&]() { return item->isVisible(); }));
    click(view, item);
    CHECK(about.open() && win->isVisible());

    CHECK(about.uiVersion() == QString::fromLatin1(version::version()));
    CHECK(about.uiBuildId() == QString::fromLatin1(version::build_id()));
    CHECK(about.license() == QStringLiteral("GPL-3.0-or-later"));
    CHECK(named(win, QStringLiteral("aboutUiVersion"))->property("value").toString() == about.uiVersion());
    QQuickItem* notice = named(win, QStringLiteral("aboutRestartNotice"));
    CHECK(notice != nullptr);
    const QString protocol = QString::number(api::kProtocolVersion);
    if (with_about) {
        // Bounded by ticks: each one polls the fake's replies.
        CHECK(QTest::qWaitFor([&]() {
            model.tick();
            return about.engineVersion() != kUnknown;
        }));
        const api::AboutInfo fake_info = api::testing::fake_about_info();
        CHECK(about.engineVersion() == QString::fromStdString(fake_info.version));
        CHECK(about.engineBuildId() == QString::fromStdString(fake_info.build_id));
        CHECK(about.engineProtocol() == protocol);
        CHECK(about.engineChannel() == AboutModel::channelText(QStringLiteral("dev")));
        // The fake is never this build: the notice shows.
        CHECK(about.versionsDiffer() && notice->isVisible());
        CHECK(named(win, QStringLiteral("aboutEngineVersion"))->property("value").toString() ==
              QStringLiteral("0.0.0+fake"));
    } else {
        for (int i = 0; i < 5; ++i) model.tick();
        CHECK(about.engineVersion() == kUnknown && about.engineBuildId() == kUnknown);
        CHECK(about.engineProtocol() == protocol);
        CHECK(!about.versionsDiffer() && !notice->isVisible());
    }

    QQuickItem* pane = named(win, QStringLiteral("aboutPaneText"));
    CHECK(pane->property("text").toString().contains(QStringLiteral("Qt 6")));
    click(view, named(win, QStringLiteral("aboutLicenseText")));
    CHECK(pane->property("text").toString().contains(QStringLiteral("GNU GENERAL PUBLIC LICENSE")));
    CHECK(about.copyText().contains(about.uiVersion()));

    click(view, named(win, QStringLiteral("aboutClose")));
    CHECK(!about.open() && !win->isVisible());
    return 0;
}

// The model alone: UnknownCommand and a stale seq; the same build has no notice.
int run_model() {
    uint64_t next = 0;
    AboutModel::Link link;
    link.connected = [] { return true; };
    link.capabilities = [] { return std::vector<std::string>{api::kCapabilityAbout}; };
    link.send_about = [&next] { return ++next; };
    AboutModel about(link);
    about.setOpen(true);
    CHECK(next == 1);
    CommandOutcome r;
    r.seq = 1;
    r.command = api::kCommandAboutGet;
    r.result = DispatchResult::UnknownCommand;
    about.onReply(r);
    CHECK(about.engineVersion() == kUnknown && !about.versionsDiffer());

    about.refresh();
    api::AboutInfo same;
    same.version = version::version();
    same.build_id = version::build_id();
    same.commit_date = version::commit_date();
    same.channel = version::channel();
    same.protocol = api::kProtocolVersion;
    same.license = version::kLicenseSpdx;
    r.result = DispatchResult::Ok;
    r.message = api::encode_about_info(same);
    r.seq = 1;   // an older request's answer: not this one
    about.onReply(r);
    CHECK(about.engineVersion() == kUnknown);
    r.seq = 2;
    about.onReply(r);
    CHECK(about.engineVersion() == about.uiVersion() && !about.versionsDiffer());

    // No engine attached: nothing is sent.
    AboutModel::Link none = link;
    none.connected = [] { return false; };
    AboutModel offline(none);
    offline.setOpen(true);
    CHECK(next == 2 && offline.engineProtocol() == kUnknown);
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    register_types();
    if (run_model() != 0) return 1;
    if (run_window(true) != 0) return 1;
    if (run_window(false) != 0) return 1;
    std::printf("ui_about_window: all passed\n");
    return 0;
}
