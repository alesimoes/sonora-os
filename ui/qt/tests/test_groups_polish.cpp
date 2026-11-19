// SPDX-License-Identifier: GPL-3.0-or-later
//
// Groups polish in the real QML on the offscreen platform: the Create Group
// dialog keeps its colour swatches and link buttons inside its bounds; the
// Groups list opens and folds by window.groups_list at a narrow window; and a
// track header keeps its controls where they were with or without group chips, the chips
// clear of the name, playlist menu and meter. Geometry only; no wall clock.
#include <QGuiApplication>
#include <QQuickItem>
#include <QQuickView>
#include <QTest>
#include <cstdio>
#include <string>

#include "edit_controller.h"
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

QRectF sceneRect(QQuickItem* i) {
    return QRectF(i->mapToScene(QPointF(0, 0)), QSizeF(i->width(), i->height()));
}

struct Rig {
    test::RecordingAdapter engine{4, api::testing::FakeEngine::engine_commands()};
    KeyMap map;
    model::Snapshot demo = make_demo_session(4, 48000);
    ModelDocument document{std::move(demo)};
    SyntheticPeakSource peaks{48000, 120.0};
    SessionModel session{document, peaks, true};
    KeyRouter router;
    TransportModel transport{
        [this]() -> const model::SessionSettings& { return session.controller().snapshot().settings; },
        [this]() { return session.controller().selection().insertion; }};
    ShellModel model;
    QQuickView view;
    QQuickItem* root = nullptr;

    static KeyMap load() {
        KeyMap m;
        std::string err;
        OK(KeyMap::load_file(std::string(SONORA_KEYMAP_DIR) + "/protools.json", m, err));
        return m;
    }

    explicit Rig(int width)
        : map(load()),
          router(map, engine.info().implemented_commands,
                 [this](const std::string& c, const CommandContext& ctx) {
                     return engine.send(c, ctx);
                 }),
          model(engine, router) {
        session.installCommands(router.local());
        transport.installCommands(router.local());
        router.prepare(qt_device_chords(true));
        link_transport(model, session, transport);
        view.resize(width, 720);
        view.setInitialProperties({{QStringLiteral("shell"), QVariant::fromValue(&model)},
                                   {QStringLiteral("session"), QVariant::fromValue(&session)}});
        view.setSource(QUrl(QStringLiteral("qrc:/sonora/qml/Main.qml")));
        for (const auto& e : view.errors()) std::fprintf(stderr, "%s\n", qPrintable(e.toString()));
        OK(view.status() == QQuickView::Ready);
        if (view.status() != QQuickView::Ready) return;
        root = view.rootObject();
        root->setProperty("transport", QVariant::fromValue(&transport));
        view.show();
        model.tick();
    }
    QQuickItem* item(const char* name) const {
        return root ? named(root, QString::fromLatin1(name)) : nullptr;
    }
};


bool inside(QQuickItem* outer, QQuickItem* in) {
    return outer->isVisible() && in->isVisible() && sceneRect(outer).contains(sceneRect(in));
}

void check_dialog_bounds() {
    Rig r(1280);
    if (r.root == nullptr) return;
    QQuickItem* panel = r.item("newGroupDialog");
    OK(panel != nullptr);
    if (panel == nullptr) return;
    QMetaObject::invokeMethod(panel->parentItem(), "show", Q_ARG(QVariant, QStringLiteral("G")),
                              Q_ARG(QVariant, 2));
    r.view.grabWindow();
    OK(panel->isVisible());
    for (int i = 0; i < 16; ++i) {
        QQuickItem* sw = r.item(("newGroupColour" + std::to_string(i)).c_str());
        OK(sw != nullptr && inside(panel, sw));
    }
    for (const char* n : {"newGroupColourKeep", "newGroupAttr_volume", "newGroupAttr_mute",
                          "newGroupAttr_solo", "newGroupAttr_record", "newGroupAttr_selection"}) {
        QQuickItem* it = r.item(n);
        OK(it != nullptr && inside(panel, it));
    }
}

void check_list_command_narrow() {
    Rig r(800);
    if (r.root == nullptr) return;
    r.view.grabWindow();
    QQuickItem* list = r.item("groupsList");
    OK(list != nullptr);
    if (list == nullptr) return;
    OK(!list->property("open").toBool());
    const qreal rail = list->width();
    CommandContext none;
    OK(r.router.local().dispatch("window.groups_list", none) == DispatchResult::Ok);
    r.view.grabWindow();
    OK(list->property("open").toBool() && list->width() > rail);
    OK(r.session.groupsListOpen());
    OK(r.router.local().dispatch("window.groups_list", none) == DispatchResult::Ok);
    r.view.grabWindow();
    OK(!list->property("open").toBool() && list->width() == rail);
}

QRectF relRect(QQuickItem* header, QQuickItem* i) {
    return QRectF(i->mapToItem(header, QPointF(0, 0)), QSizeF(i->width(), i->height()));
}

void check_header_with_group() {
    Rig r(1280);
    if (r.root == nullptr) return;
    r.view.grabWindow();
    const char* names[] = {"kindBadge0", "trackName0", "editInput0", "editSolo0", "editAutoMode0",
                           "editMeter0", "trackColour0", "editTrackInput0"};
    QQuickItem* header = r.item("trackHeader0");
    OK(header != nullptr);
    if (header == nullptr) return;
    QRectF before[8];
    for (int i = 0; i < 8; ++i) {
        QQuickItem* it = r.item(names[i]);
        OK(it != nullptr);
        if (it != nullptr) before[i] = relRect(header, it);
    }
    const QRectF headerBefore = sceneRect(header);
    // The dialog's own path, so the session announces the change to the QML.
    OK(r.session.controller().select_tracks({0, 1}));
    OK(r.session.createGroup(QStringLiteral("Drums"), QStringLiteral("mix"),
                             {QStringLiteral("volume"), QStringLiteral("mute")}, -1));
    for (int i = 0; i < 8; ++i) r.model.tick();
    r.view.grabWindow();
    QQuickItem* chips = r.item("headerGroupTags0");
    OK(chips != nullptr && chips->isVisible());
    OK(sceneRect(header) == headerBefore);
    for (int i = 0; i < 8; ++i) {
        QQuickItem* it = r.item(names[i]);
        // The name's width gives way to the chips; its place and height do not.
        if (it != nullptr) {
            const QRectF now = relRect(header, it), was = before[i];
            OK(now.topLeft() == was.topLeft() && now.height() == was.height());
            if (i != 1) OK(now.width() == was.width());
        }
    }
    if (chips == nullptr || !chips->isVisible()) return;
    const QRectF c = relRect(header, chips);
    OK(QRectF(0, 0, header->width(), header->height()).contains(c));
    for (const char* n : {"editMeter0", "kindBadge0", "playlistSelector0", "editSolo0", "editAutoMode0"}) {
        OK(!c.intersects(relRect(header, r.item(n))));
    }
    const QRectF name = relRect(header, r.item("trackName0"));
    OK(name.right() <= c.left());
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    if (!sonora_test::registerTestFont()) return 1;
    register_types();
    check_dialog_bounds();
    check_list_command_narrow();
    check_header_with_group();
    if (failures != 0) std::fprintf(stderr, "%d failure(s)\n", failures);
    return failures == 0 ? 0 : 1;
}
