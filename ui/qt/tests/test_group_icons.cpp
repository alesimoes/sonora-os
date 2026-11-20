// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Groups list's row buttons in the real QML (ui.group_override_modifier,
// slice F): the eye and the chain are SVG icons, not font glyphs. Each shows
// its "on" icon while the tracks are shown / the group is on and its "off"
// icon otherwise, carries its tooltip and loads its SVG (a missing resource
// would leave a silently empty button).
#include <QGuiApplication>
#include <QQuickItem>
#include <QQuickView>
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

#define OK(cond)                                                                  \
    do {                                                                          \
        if (!(cond)) {                                                            \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++failures;                                                           \
        }                                                                         \
    } while (0)

QQuickItem* named(QQuickItem* item, const QString& name) {
    if (item->objectName() == name) return item;
    for (QQuickItem* c : item->childItems()) {
        if (QQuickItem* f = named(c, name)) return f;
    }
    return nullptr;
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

    Rig()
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
        view.resize(1280, 720);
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
    void refresh() {
        view.grabWindow();
        model.tick();
        view.grabWindow();
    }
};

void check_icons() {
    Rig r;
    if (r.root == nullptr) return;
    std::string why;
    OK(r.session.controller().group_track_list({0, 1}, "Kit", model::kGroupVolume, -1, why));
    r.session.documentUpdated();
    if (QQuickItem* list = r.item("groupsList")) list->setProperty("open", true);
    r.refresh();
    // The rows are rebuilt when the model changes, so each check looks the
    // button up again.
    auto button = [&r](const char* name) { return r.item(name); };
    auto icon_name = [&](const char* name) {
        QQuickItem* b = button(name);
        return b != nullptr ? b->property("iconName").toString() : QString();
    };
    // On screen: the SVG rasterised (the Icon item sets `loaded` when painted).
    auto drawn = [&](const char* name) {
        QQuickItem* b = button(name);
        QQuickItem* i = b != nullptr ? named(b, QStringLiteral("icon")) : nullptr;
        return i != nullptr && i->property("loaded").toBool();
    };
    QQuickItem* chain = button("groupActive0");
    QQuickItem* eye = button("groupHide0");
    OK(chain != nullptr && eye != nullptr);
    if (chain == nullptr || eye == nullptr) return;

    OK(chain->property("tip").toString() == "Group on/off");
    OK(eye->property("tip").toString() == "Show/Hide tracks");
    OK(icon_name("groupActive0") == "group-link");
    OK(icon_name("groupHide0") == "group-eye");
    OK(drawn("groupActive0") && drawn("groupHide0"));

    // Suspended: the chain breaks.
    OK(r.session.setGroupActive(0, false));
    r.session.documentUpdated();
    r.refresh();
    OK(icon_name("groupActive0") == "group-link-broken");
    OK(drawn("groupActive0"));

    // The crossed eye is the "off" icon of the same button: its SVG loads.
    QQuickItem* again = button("groupHide0");
    OK(again != nullptr);
    if (again == nullptr) return;
    again->setProperty("on", false);
    r.refresh();
    OK(icon_name("groupHide0") == "group-eye-off");
    OK(drawn("groupHide0"));
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    if (!sonora_test::registerTestFont()) return 1;
    register_types();
    check_icons();
    if (failures != 0) std::fprintf(stderr, "%d failure(s)\n", failures);
    return failures == 0 ? 0 : 1;
}
