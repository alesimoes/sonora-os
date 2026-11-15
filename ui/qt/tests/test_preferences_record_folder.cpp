// SPDX-License-Identifier: GPL-3.0-or-later
//
// Preferences' record folder (ADR-0204 amendment of 2026-11-15, protocol 76),
// over the contract's fake store: the row shows what the engine holds
// ("sessions folder" for none); a folder typed or chosen is sent whole; the
// engine's refusal shows in the window and the old folder stays; and the
// chooser browses folders, skipping hidden ones, opening where a folder
// that is gone used to be. The real QML, with engineSettings in its context.
#include <QDir>
#include <QGuiApplication>
#include <QQmlContext>
#include <QQuickItem>
#include <QQuickView>
#include <QTemporaryDir>
#include <QTest>
#include <cstdio>
#include <string>

#include "control_adapter.h"
#include "key_router.h"
#include "peak_source.h"
#include "preferences.h"
#include "qt_keys.h"
#include "register_types.h"
#include "session_model.h"
#include "shell_model.h"
#include "sonora/api/fake_engine.h"
#include "sonora/api/fake_engine_settings.h"
#include "timeline_document.h"

using namespace sonora;
using namespace sonora::ui;
using namespace sonora::ui::model;

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            return 1;                                                            \
        }                                                                        \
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

// The controls answered at once by the fake store, as a socket would later.
void wire(EngineSettingsControls& m, api::FakeEngineSettings& fake, int& sent) {
    m.set_sender([&m, &fake, &sent](const api::EngineSettingsSet& s) {
        ++sent;
        m.on_report(fake.set(s));
        return uint64_t{1};
    });
    m.on_report(fake.report());
}

int the_row_follows_the_engine() {
    EngineSettingsControls m;
    api::FakeEngineSettings fake;
    int sent = 0;
    wire(m, fake, sent);
    CHECK(m.recordFolder() == "sessions folder");

    CHECK(m.set("recordfolder", "/media/usb/Takes"));
    CHECK(fake.held().record_folder == "/media/usb/Takes");
    CHECK(m.recordFolder() == "/media/usb/Takes" && m.refusal().isEmpty());
    // The other values went out as the engine holds them.
    CHECK(fake.held().automatch_ms == 250 && fake.held().backup_count == 20);

    // Not absolute: the contract refuses it in words; the folder stays.
    CHECK(m.set("recordfolder", "Takes"));
    CHECK(m.refusal().contains("not an absolute folder"));
    CHECK(m.recordFolder() == "/media/usb/Takes");

    // The engine's own check refuses one it cannot use; its words show.
    fake.refuse_record_folder("record folder /media/gone cannot be made: No such device");
    CHECK(m.set("recordfolder", "/media/gone"));
    CHECK(m.refusal().contains("/media/gone cannot be made"));
    CHECK(fake.held().record_folder == "/media/usb/Takes");
    fake.refuse_record_folder("");

    // Back to the sessions folder, typed as it is shown.
    CHECK(m.set("recordfolder", "sessions folder"));
    CHECK(fake.held().record_folder.empty() && m.recordFolder() == "sessions folder");
    CHECK(sent == 4);
    return 0;
}

int the_chooser_browses() {
    QTemporaryDir tmp;
    CHECK(tmp.isValid());
    const QString root = QDir(tmp.path()).absolutePath();
    CHECK(QDir(root).mkpath("b/inner") && QDir(root).mkpath("A") && QDir(root).mkpath(".hidden"));

    FolderPicker p(nullptr, {QVariantMap{{"name", "Root"}, {"path", root}}});
    CHECK(!p.shown());
    // A folder that is gone opens at the nearest one above it.
    p.show(root + "/missing/deeper");
    CHECK(p.shown() && p.folder() == root);
    CHECK(p.folders() == (QStringList{"A", "b"}));
    p.enter("b");
    CHECK(p.folder() == root + "/b" && p.folders() == QStringList{"inner"});
    p.enter("../..");   // a name, not a path
    CHECK(p.folder() == root + "/b");
    p.up();
    CHECK(p.folder() == root);
    p.go(root + "/nothing");
    CHECK(p.folder() == root);
    CHECK(p.places().size() == 1);
    p.hide();
    CHECK(!p.shown());

    // Default places start with home.
    FolderPicker d;
    CHECK(!d.places().isEmpty());
    CHECK(d.places().front().toMap().value("path").toString() == QDir::homePath());
    return 0;
}

int the_window_row() {
    api::testing::FakeEngine::Config cfg;
    cfg.tracks = 2;
    api::testing::FakeEngine fake_engine(cfg);
    ControlAdapter engine(fake_engine);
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
    ShellModel model(engine, router);
    model.tick();

    EngineSettingsControls settings;
    api::FakeEngineSettings fake;
    int sent = 0;
    wire(settings, fake, sent);

    QTemporaryDir tmp;
    CHECK(tmp.isValid());
    const QString takes = QDir(tmp.path()).absoluteFilePath("Takes");
    CHECK(QDir().mkpath(takes));

    QQuickView view;
    view.resize(1400, 1400);   // the window grows with the chooser open
    view.rootContext()->setContextProperty(QStringLiteral("engineSettings"), &settings);
    view.setInitialProperties({{QStringLiteral("shell"), QVariant::fromValue(&model)},
                               {QStringLiteral("session"), QVariant::fromValue(&session)}});
    view.setSource(QUrl(QStringLiteral("qrc:/sonora/qml/Main.qml")));
    for (const auto& e : view.errors()) std::fprintf(stderr, "%s\n", qPrintable(e.toString()));
    CHECK(view.status() == QQuickView::Ready);
    view.show();
    CHECK(QTest::qWaitForWindowExposed(&view));
    session.setPreferencesOpen(true);
    QQuickItem* win = nullptr;
    CHECK(QTest::qWaitFor([&]() {
        win = named(view.rootObject(), QStringLiteral("preferencesWindow"));
        return win != nullptr && win->isVisible();
    }));

    QQuickItem* row = named(win, QStringLiteral("prefRecordFolder"));
    QQuickItem* field = named(win, QStringLiteral("pref_engine_recordfolder"));
    QQuickItem* browse = named(win, QStringLiteral("pref_engine_recordfolder_browse"));
    QQuickItem* panel = named(win, QStringLiteral("prefRecordFolderPicker"));
    CHECK(row != nullptr && row->isVisible() && field != nullptr && browse != nullptr);
    CHECK(field->property("text").toString() == "sessions folder");
    // The other rows have no Browse button.
    QQuickItem* other = named(win, QStringLiteral("pref_engine_buffer_browse"));
    CHECK(other != nullptr && !other->isVisible());
    CHECK(panel != nullptr && !panel->isVisible());

    click(view, browse);
    CHECK(QTest::qWaitFor([&]() { return panel->isVisible(); }));
    settings.recordFolderPicker()->go(takes);
    QQuickItem* use = named(panel, QStringLiteral("folderPickerUse"));
    CHECK(use != nullptr);
    CHECK(QTest::qWaitFor([&]() { return use->isVisible() && use->width() > 0; }));
    click(view, use);
    CHECK(QTest::qWaitFor([&]() { return !panel->isVisible(); }));
    CHECK(fake.held().record_folder == takes.toStdString());
    CHECK(QTest::qWaitFor([&]() { return field->property("text").toString() == takes; }));

    // A refusal is held in the window, in the engine's words.
    fake.refuse_record_folder("record folder /media/gone cannot be written: Read-only file system");
    CHECK(settings.set("recordfolder", "/media/gone"));
    QQuickItem* refusal = named(win, QStringLiteral("prefEngineRefusal"));
    CHECK(refusal != nullptr);
    CHECK(QTest::qWaitFor([&]() {
        return refusal->isVisible() && refusal->property("text").toString().contains("Read-only");
    }));
    CHECK(field->property("text").toString() == takes);
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    register_types();
    if (the_row_follows_the_engine() || the_chooser_browses() || the_window_row()) return 1;
    std::printf("ui preferences record folder: ok\n");
    return 0;
}
