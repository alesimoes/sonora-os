// SPDX-License-Identifier: GPL-3.0-or-later
//
// The shell opens, runs and closes without one QML warning: no binding loop
// (the Edit scroll bar, the footer's status text) and no TypeError from a
// window reading a model that is not there yet or no longer is. Every such
// line was CPU spent re-evaluating, and noise that hid the real ones.
#include <QGuiApplication>
#include <QQuickItem>
#include <QQmlContext>
#include <QQuickView>
#include <QTest>
#include <cstdio>
#include <string>
#include <vector>

#include "about_model.h"
#include "control_adapter.h"
#include "key_router.h"
#include "missing_media_model.h"
#include "peak_source.h"
#include "qt_keys.h"
#include "register_types.h"
#include "session_model.h"
#include "shell_model.h"
#include "sonora/api/fake_engine.h"
#include "timeline_document.h"

using namespace sonora;
using namespace sonora::ui;
using namespace sonora::ui::model;

namespace {

std::vector<std::string>& warnings() {
    static std::vector<std::string> w;
    return w;
}

void collect(QtMsgType type, const QMessageLogContext&, const QString& msg) {
    if (type == QtDebugMsg || type == QtInfoMsg) return;
    warnings().push_back(msg.toStdString());
}

int report(const char* when) {
    if (warnings().empty()) return 0;
    for (const auto& w : warnings()) std::fprintf(stderr, "FAIL %s: %s\n", when, w.c_str());
    return 1;
}

int run() {
    api::testing::FakeEngine::Config cfg;
    cfg.tracks = 2;
    api::testing::FakeEngine fake(cfg);
    ControlAdapter engine(fake);
    std::string err;
    if (!engine.connect(err)) return 1;
    KeyMap map;
    if (!KeyMap::load_file(std::string(SONORA_KEYMAP_DIR) + "/protools.json", map, err)) return 1;
    ModelDocument doc(make_demo_session(2, 48000));
    SyntheticPeakSource peaks(48000, 120.0);
    // Declared before the view and the host, destroyed after them, as in main().
    SessionModel session(doc, peaks, true);
    KeyRouter router(map, engine.info().implemented_commands,
                     [&engine](const std::string& c, const CommandContext& ctx) {
                         return engine.send(c, ctx);
                     });
    session.installCommands(router.local());
    router.prepare(qt_device_chords(true));
    ShellModel model(engine, router);
    model.tick();

    // As main() sets it: the notification layer then loads the missing-media
    // dialog, whose model a Loader once assigned undefined before the binding.
    MissingMediaModel missing{MissingMediaModel::Hooks{}};
    QQuickView view;
    view.rootContext()->setContextProperty(QStringLiteral("missingMedia"), &missing);
    view.resize(1280, 720);
    view.setInitialProperties({{QStringLiteral("shell"), QVariant::fromValue(&model)},
                               {QStringLiteral("session"), QVariant::fromValue(&session)}});
    view.setSource(QUrl(QStringLiteral("qrc:/sonora/qml/Main.qml")));
    if (view.status() != QQuickView::Ready) return 1;
    {
        AboutHost host(view.rootObject(), model);
        view.show();
        if (!QTest::qWaitForWindowExposed(&view)) return 1;
        // Zoom in and out so the Edit scroll bar appears and hides, resizing the lanes.
        for (int round = 0; round < 3; ++round) {
            for (int i = 0; i < 8; ++i) session.wheel(400, 0, 120, false, true);
            QCoreApplication::processEvents();
            for (int i = 0; i < 24; ++i) session.wheel(400, 0, -120, false, true);
            QCoreApplication::processEvents();
        }
        if (const int bad = report("open")) return bad;
        release_scene(view);
    }
    return report("close");
}

}  // namespace

int main(int argc, char** argv) {
    qInstallMessageHandler(collect);
    QGuiApplication app(argc, argv);
    register_types();
    if (run() != 0) return 1;
    std::printf("ui_qml_startup_silent: all passed\n");
    return 0;
}
