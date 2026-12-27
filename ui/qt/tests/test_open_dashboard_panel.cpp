// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Open dashboard in the real QML, offscreen: sessions listed newest
// first with a missing-audio chip, the search filtering, Down and Return
// opening by keyboard, a double click opening, Ctrl+Delete removing a row
// from the list (and only from the list), the three actions asking for their
// dialogs, and the empty state. Nothing waits on a clock.
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QMetaObject>
#include <QQuickItem>
#include <QQuickView>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <cstdio>

#include "key_router.h"
#include "open_dashboard_fixture.h"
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

using namespace sonora;
using namespace sonora::ui;

namespace {

int failures = 0;

#define OK(cond)                                                                  \
    do {                                                                          \
        if (!(cond)) {                                                            \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++failures;                                                           \
        }                                                                         \
    } while (0)

void collect(QQuickItem* item, const QString& name, QList<QQuickItem*>& out) {
    if (item->objectName() == name) out << item;
    for (QQuickItem* c : item->childItems()) collect(c, name, out);
}
QQuickItem* named(QQuickItem* item, const QString& name) {
    QList<QQuickItem*> all;
    collect(item, name, all);
    return all.isEmpty() ? nullptr : all.first();
}
QList<QQuickItem*> all_named(QQuickItem* item, const QString& name) {
    QList<QQuickItem*> all;
    collect(item, name, all);
    return all;
}

struct Rig {
    test::RecordingAdapter engine{4, api::testing::FakeEngine::engine_commands()};
    KeyMap map;
    model::Snapshot demo = make_demo_session(4, 48000);
    ModelDocument document{std::move(demo)};
    SyntheticPeakSource peaks{48000, 120.0};
    SessionModel session{document, peaks, true};
    KeyRouter router;
    ShellModel model;
    QQuickView view;
    QQuickItem* root = nullptr;
    QQuickItem* panel = nullptr;
    QTemporaryDir dir;

    static KeyMap load() {
        KeyMap m;
        std::string err;
        OK(KeyMap::load_file(std::string(SONORA_KEYMAP_DIR) + "/protools.json", m, err));
        return m;
    }

    Rig()
        : map(load()),
          router(map, engine.info().implemented_commands,
                 [this](const std::string& c, const CommandContext& ctx) {
                     return engine.send(c, ctx);
                 }),
          model(engine, router) {
        session.setSessionsDir(dir.path());
        session.installCommands(router.local());
        router.prepare(qt_device_chords(true));
        view.resize(1280, 720);
        view.setInitialProperties({{QStringLiteral("shell"), QVariant::fromValue(&model)},
                                   {QStringLiteral("session"), QVariant::fromValue(&session)}});
        view.setSource(QUrl(QStringLiteral("qrc:/sonora/qml/Main.qml")));
        for (const auto& e : view.errors()) std::fprintf(stderr, "%s\n", qPrintable(e.toString()));
        OK(view.status() == QQuickView::Ready);
        if (view.status() != QQuickView::Ready) return;
        root = view.rootObject();
        view.show();
        OK(QTest::qWaitForWindowExposed(&view));
        model.tick();
        panel = named(root, QStringLiteral("openPanel"));
        OK(panel != nullptr);
    }
    void show() {
        QMetaObject::invokeMethod(panel, "show");
        view.grabWindow();
    }
    int rows() const { return all_named(root, QStringLiteral("openRow")).size(); }
    QString first_name() const {
        auto* list = panel->property("list").value<QQuickItem*>();
        const QVariantList r = panel->property("rows").toList();
        Q_UNUSED(list);
        return r.isEmpty() ? QString() : r.first().toMap().value(QStringLiteral("name")).toString();
    }
    QQuickItem* search() const { return panel->property("search").value<QQuickItem*>(); }
    void type(const QString& text) {
        search()->setProperty("text", text);
        view.grabWindow();
    }
};

void age(const QString& file, int days) {
    QFile f(file);
    if (f.open(QIODevice::ReadWrite)) {
        f.setFileTime(QDateTime::currentDateTime().addDays(-days), QFileDevice::FileModificationTime);
    }
}

void test_list_order_search_and_chip() {
    Rig r;
    if (r.panel == nullptr) return;
    const QString old_ = ui::testing::save_listed_session(r.dir.path(), "Alpha Old", 48000, 8, false);
    const QString mid = ui::testing::save_listed_session(r.dir.path(), "Beta Mid", 44100, 12, true);
    const QString fresh = ui::testing::save_listed_session(r.dir.path(), "Gamma New", 96000, 2, false);
    OK(!old_.isEmpty() && !mid.isEmpty() && !fresh.isEmpty());
    age(old_, 30);
    age(mid, 5);
    r.show();
    OK(r.panel->isVisible());
    OK(r.rows() == 3);
    OK(r.first_name() == QStringLiteral("Gamma New"));
    // Missing audio is said on the row: Beta names a file that is not there.
    const auto status = all_named(r.root, QStringLiteral("openStatus"));
    int shown = 0;
    for (QQuickItem* s : status) shown += s->isVisible() ? 1 : 0;
    OK(shown == 1);

    r.type(QStringLiteral("alp"));
    OK(r.rows() == 1);
    OK(r.first_name() == QStringLiteral("Alpha Old"));
    r.type(QStringLiteral("zzz"));
    OK(r.rows() == 0);
    r.type(QString());
    OK(r.rows() == 3);

    // Name order.
    QMetaObject::invokeMethod(r.panel, "rebuild");
    r.panel->setProperty("byName", true);
    QMetaObject::invokeMethod(r.panel, "rebuild");
    OK(r.first_name() == QStringLiteral("Alpha Old"));
}

void test_keyboard_opens_and_removes() {
    Rig r;
    if (r.panel == nullptr) return;
    const QString a = ui::testing::save_listed_session(r.dir.path(), "One", 48000, 2, false);
    const QString b = ui::testing::save_listed_session(r.dir.path(), "Two", 48000, 3, false);
    OK(!a.isEmpty() && !b.isEmpty());
    age(a, 2);  // One is older, so Two heads the list
    r.show();
    OK(r.search()->hasActiveFocus());

    // Down selects the second row; Ctrl+Delete hides it, never deleting it.
    QTest::keyClick(&r.view, Qt::Key_Down);
    OK(r.panel->property("list").value<QQuickItem*>()->property("currentIndex").toInt() == 1);
    QTest::keyClick(&r.view, Qt::Key_Delete, Qt::ControlModifier);
    OK(r.rows() == 1);
    OK(QFileInfo(a).isFile());
    // The list stays that way the next time it is shown.
    r.show();
    OK(r.rows() == 1);

    // Return opens the selected row.
    QTest::keyClick(&r.view, Qt::Key_Return);
    OK(r.session.sessionFile() == b);
    OK(!r.panel->isVisible());
}

void test_double_click_opens_and_escape_closes() {
    Rig r;
    if (r.panel == nullptr) return;
    const QString f = ui::testing::save_listed_session(r.dir.path(), "Solo", 48000, 2, false);
    OK(!f.isEmpty());
    r.show();
    QQuickItem* row = named(r.root, QStringLiteral("openRow"));
    OK(row != nullptr);
    if (row == nullptr) return;
    const QPoint at = row->mapToScene(QPointF(40, row->height() / 2)).toPoint();
    QTest::mouseDClick(&r.view, Qt::LeftButton, Qt::NoModifier, at);
    OK(r.session.sessionFile() == f);
    OK(!r.panel->isVisible());

    r.show();
    OK(r.panel->isVisible());
    QTest::keyClick(&r.view, Qt::Key_Escape);
    OK(!r.panel->isVisible());
}

void test_actions_and_empty_state() {
    Rig r;
    if (r.panel == nullptr) return;
    r.show();
    OK(r.rows() == 0);
    QSignalSpy made(r.panel, SIGNAL(newRequested()));
    QSignalSpy templated(r.panel, SIGNAL(templateRequested()));
    QSignalSpy imported(r.panel, SIGNAL(importRequested()));
    for (const char* name : {"openNew", "openNewFromTemplate", "openImport"}) {
        r.show();
        QQuickItem* b = named(r.root, QString::fromLatin1(name));
        OK(b != nullptr);
        if (b == nullptr) continue;
        const QPoint c = b->mapToScene(QPointF(b->width() / 2, b->height() / 2)).toPoint();
        QTest::mouseClick(&r.view, Qt::LeftButton, Qt::NoModifier, c);
        OK(!r.panel->isVisible());
    }
    OK(made.count() == 1);
    OK(templated.count() == 1);
    OK(imported.count() == 1);
}

// Versions: the chosen session's files in place of the sessions, and back.
// A session handed over while this one has edits is chosen, not opened.
void test_versions_and_a_session_handed_over() {
    Rig r;
    if (r.panel == nullptr) return;
    const QString f = ui::testing::save_listed_session(r.dir.path(), "Solo", 48000, 2, false);
    const QString backup = QFileInfo(f).absolutePath() + QStringLiteral("/Session File Backups/Solo.20260101-080000.sonora");
    OK(QDir().mkpath(QFileInfo(backup).absolutePath()) && QFile::copy(f, backup));
    r.show();
    OK(named(r.root, QStringLiteral("openBrowse"))->isVisible());
    QMetaObject::invokeMethod(r.panel, "showVersions");
    r.view.grabWindow();
    OK(r.rows() == 2 && r.first_name() == QStringLiteral("As last saved"));
    // Nothing here is removed from a list, and Escape goes back, not out.
    QTest::keyClick(&r.view, Qt::Key_Delete, Qt::ControlModifier);
    OK(r.rows() == 2);
    QTest::keyClick(&r.view, Qt::Key_Escape);
    OK(r.panel->isVisible() && r.first_name() == QStringLiteral("Solo"));
    QMetaObject::invokeMethod(r.panel, "showVersions");
    QTest::keyClick(&r.view, Qt::Key_Down);
    QTest::keyClick(&r.view, Qt::Key_Return);
    OK(r.session.sessionFile() == backup && !r.panel->isVisible());

    std::string why;
    OK(r.session.controller().set_gain(0, -3.0f, why) && r.session.dirty());
    QTemporaryDir stick;
    const QString away = ui::testing::save_listed_session(stick.path(), "Away", 48000, 3, false);
    QMetaObject::invokeMethod(r.root, "offerSession", Q_ARG(QVariant, QVariant(away)));
    r.view.grabWindow();
    OK(r.panel->isVisible() && r.session.sessionFile() == backup);
    OK(r.panel->property("problem").toString().contains(QStringLiteral("unsaved edits")));
    r.panel->setProperty("discard", true);
    QTest::keyClick(&r.view, Qt::Key_Return);
    OK(r.session.sessionFile() == away && !r.panel->isVisible());
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    if (!sonora_test::registerTestFont()) return 1;
    register_types();
    test_list_order_search_and_chip();
    test_keyboard_opens_and_removes();
    test_double_click_opens_and_escape_closes();
    test_actions_and_empty_state();
    test_versions_and_a_session_handed_over();
    if (failures != 0) std::fprintf(stderr, "%d failure(s)\n", failures);
    return failures == 0 ? 0 : 1;
}
