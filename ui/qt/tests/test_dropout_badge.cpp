// SPDX-License-Identifier: GPL-3.0-or-later
//
// The dropout triangle in the top bar, in the real Main.qml on a frameless
// desktop window: a real pointer over it (not the forced `hot`) shows a bubble
// inside the window that says what the number counts.
#include <QGuiApplication>
#include <QQuickItem>
#include <QQuickView>
#include <QTest>
#include <cstdio>
#include <string>

#include "key_router.h"
#include "peak_source.h"
#include "qt_keys.h"
#include "recording_adapter.h"
#include "register_types.h"
#include "session_model.h"
#include "shell_model.h"
#include "sonora/api/fake_engine.h"
#include "sonora/keymap.h"
#include "test_font_helper.h"
#include "timeline_document.h"
#include "transport_model.h"

using namespace sonora;
using namespace sonora::ui;

namespace {

int failures = 0;

#define OK(cond)                                                                    \
    do {                                                                            \
        if (!(cond)) {                                                              \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);   \
            ++failures;                                                             \
        }                                                                           \
    } while (0)

QQuickItem* named(QQuickItem* item, const QString& name) {
    if (item->objectName() == name) return item;
    for (QQuickItem* c : item->childItems()) {
        if (QQuickItem* f = named(c, name)) return f;
    }
    return nullptr;
}

void test_hover_says_what_is_counted(int width) {
    test::RecordingAdapter engine{4, api::testing::FakeEngine::engine_commands()};
    KeyMap map;
    std::string err;
    OK(KeyMap::load_file(std::string(SONORA_KEYMAP_DIR) + "/protools.json", map, err));
    ModelDocument document{make_demo_session(4, 48000)};
    SyntheticPeakSource peaks{48000, 120.0};
    SessionModel session{document, peaks, true};
    KeyRouter router{map, engine.info().implemented_commands,
                     [&engine](const std::string& c, const CommandContext& ctx) { return engine.send(c, ctx); }};
    TransportModel transport{
        [&session]() -> const model::SessionSettings& { return session.controller().snapshot().settings; },
        [&session]() { return session.controller().selection().insertion; }};
    ShellModel shell{engine, router};
    session.installCommands(router.local());
    transport.installCommands(router.local());
    router.prepare(qt_device_chords(true));
    link_transport(shell, session, transport);

    QQuickView view;
    view.setFlags(view.flags() | Qt::FramelessWindowHint);
    view.resize(width, 720);
    view.setInitialProperties({{QStringLiteral("shell"), QVariant::fromValue(&shell)},
                               {QStringLiteral("session"), QVariant::fromValue(&session)}});
    view.setSource(QUrl(QStringLiteral("qrc:/sonora/qml/Main.qml")));
    OK(view.status() == QQuickView::Ready);
    if (view.status() != QQuickView::Ready) return;
    view.rootObject()->setProperty("transport", QVariant::fromValue(&transport));
    view.show();
    engine.snapshot.xruns = 1;
    for (int i = 0; i < 4; ++i) shell.tick();
    view.grabWindow();   // polish: the rows lay out lazily

    QQuickItem* badge = named(view.rootObject(), QStringLiteral("xrunBadge"));
    OK(badge != nullptr && badge->isVisible());
    if (badge == nullptr) return;
    QQuickItem* tip = named(badge, QStringLiteral("dropoutTip"));
    OK(tip != nullptr && !tip->isVisible());
    if (tip == nullptr) return;

    const QPointF centre = badge->mapToScene(QPointF(badge->width() / 2, badge->height() / 2));
    QTest::mouseMove(&view, QPoint(1, 700));
    QTest::mouseMove(&view, centre.toPoint());
    OK(QTest::qWaitFor([tip]() { return tip->isVisible(); }));
    const QImage shot = view.grabWindow();

    const QString text = tip->property("text").toString();
    OK(text.startsWith(QStringLiteral("Audio dropouts: 1 xrun, 0 disk overruns.")));
    OK(text.contains(QStringLiteral("has a gap")));
    OK(text.contains(QStringLiteral("not per take")));
    const QRectF box = tip->mapRectToScene(QRectF(0, 0, tip->width(), tip->height()));
    OK(QRectF(0, 0, view.width(), view.height()).contains(box));
    // For looking at it by hand; unset in CI.
    const QByteArray out = qgetenv("SONORA_TEST_GRAB");
    if (!out.isEmpty()) shot.save(QString::fromLocal8Bit(out));
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    if (!sonora_test::registerTestFont()) return 1;
    register_types();
    test_hover_says_what_is_counted(1920);
    if (failures == 0) std::printf("test_dropout_badge: all tests passed\n");
    return failures == 0 ? 0 : 1;
}
