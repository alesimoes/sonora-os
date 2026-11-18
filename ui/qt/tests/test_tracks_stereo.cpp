// SPDX-License-Identifier: GPL-3.0-or-later
//
// Track > Combine to Stereo and Split to Mono (ADR-0279), in the real QML over
// FakeEngine's wire: each entry is enabled for its own selection only, sends
// the selected tracks' model ids, is absent from an engine that does not
// announce track.stereo_combine, and the engine's refusal is a held notice.
#include <QGuiApplication>
#include <QQuickItem>
#include <QQuickView>
#include <QStyleHints>
#include <QTest>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

#include "control_adapter.h"
#include "key_router.h"
#include "peak_source.h"
#include "qt_keys.h"
#include "register_types.h"
#include "session_model.h"
#include "shell_model.h"
#include "sonora/api/fake_engine.h"
#include "sonora/api/messages.h"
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

// Tracks 0, 1 and 2 mono, track 3 stereo.
Snapshot session_with_one_stereo() {
    Snapshot snap = make_empty_session(4, kRate);
    auto edit = std::make_shared<sonora::model::EditState>(*snap.edit);
    auto t = std::make_shared<sonora::model::TrackEdit>(*edit->tracks[3]);
    t->channels = 2;
    edit->tracks[3] = t;
    snap.edit = edit;
    return snap;
}

struct Rig {
    api::testing::FakeEngine fake;
    ControlAdapter engine;
    KeyMap map;
    ModelDocument doc;
    SyntheticPeakSource peaks;
    SessionModel session;
    std::string sent_command, sent_argument;
    std::unique_ptr<KeyRouter> router;
    std::unique_ptr<ShellModel> model;
    QQuickView view;

    explicit Rig(const api::testing::FakeEngine::Config& cfg)
        : fake(cfg), engine(fake), doc(session_with_one_stereo()), peaks(kRate, 120.0),
          session(doc, peaks, true) {}

    bool start() {
        std::string err;
        if (!engine.connect(err)) return false;
        if (!KeyMap::load_file(std::string(SONORA_KEYMAP_DIR) + "/protools.json", map, err)) return false;
        router = std::make_unique<KeyRouter>(
            map, engine.info().implemented_commands,
            [this](const std::string& c, const CommandContext& ctx) {
                if (c.compare(0, 6, "track.") == 0) {
                    sent_command = c;
                    sent_argument = ctx.argument;
                }
                return engine.send(c, ctx);
            });
        session.installCommands(router->local());
        router->prepare(qt_device_chords(true));
        model = std::make_unique<ShellModel>(engine, *router);
        session.setCommandSender([this](const QString& command, const QString& argument) {
            model->invokeWith(command, -1, argument);
        });
        model->tick();
        view.resize(1280, 720);
        view.setInitialProperties({{QStringLiteral("shell"), QVariant::fromValue(model.get())},
                                   {QStringLiteral("session"), QVariant::fromValue(&session)}});
        view.setSource(QUrl(QStringLiteral("qrc:/sonora/qml/Main.qml")));
        for (const auto& e : view.errors()) std::fprintf(stderr, "%s\n", qPrintable(e.toString()));
        if (view.status() != QQuickView::Ready) return false;
        view.show();
        return QTest::qWaitForWindowExposed(&view);
    }

    QQuickItem* root() { return view.rootObject(); }

    void select(std::vector<int> rows) {
        session.controller().select_tracks(std::move(rows));
        QMetaObject::invokeMethod(&session, "selectionChanged");
        QMetaObject::invokeMethod(&session, "editStateChanged");
    }

    // The Track menu, freshly opened over the current selection.
    bool open_menu() {
        QQuickItem* menu = named(root(), QStringLiteral("trackMenu"));
        if (menu->isVisible()) click(view, named(root(), QStringLiteral("trackMenuButton")));
        click(view, named(root(), QStringLiteral("trackMenuButton")));
        QQuickItem* item = named(root(), QStringLiteral("trackNew"));
        return QTest::qWaitFor([&]() { return item->isVisible(); });
    }

    bool enabled(const char* name) {
        QQuickItem* i = named(root(), QString::fromLatin1(name));
        return i != nullptr && i->property("available").toBool();
    }

    std::string id_of(int row) {
        return std::to_string(session.controller().snapshot().edit->tracks[static_cast<std::size_t>(row)]->id);
    }
};

api::testing::FakeEngine::Config with_capability() {
    api::testing::FakeEngine::Config cfg;
    cfg.tracks = 4;
    cfg.capabilities.push_back(api::kCapabilityStereoCombine);
    return cfg;
}

int enablement_and_command() {
    Rig r(with_capability());
    CHECK(r.start());
    CHECK(r.model->stereoCombineAvailable());

    // Two mono tracks: Combine only, sending both ids in row order.
    r.select({0, 1});
    CHECK(r.session.stereoFold() == QLatin1String("combine"));
    CHECK(r.open_menu());
    CHECK(r.enabled("trackCombineStereo") && !r.enabled("trackSplitMono"));
    click(r.view, named(r.root(), QStringLiteral("trackCombineStereo")));
    r.model->tick();
    CHECK(r.sent_command == "track.combine_stereo");
    CHECK(r.sent_argument == r.id_of(0) + " " + r.id_of(1));

    // One stereo track: Split only, with its id.
    r.sent_command.clear();
    r.select({3});
    CHECK(r.open_menu());
    CHECK(r.enabled("trackSplitMono") && !r.enabled("trackCombineStereo"));
    // Qt reads two clicks closer than the double-click interval as a
    // double click, which the button does not take as a click.
    QTest::qWait(QGuiApplication::styleHints()->mouseDoubleClickInterval() + 1);
    click(r.view, named(r.root(), QStringLiteral("trackSplitMono")));
    CHECK(r.sent_command == "track.split_mono" && r.sent_argument == r.id_of(3));

    // Neither: one mono track, three tracks, a mono beside a stereo one.
    r.sent_command.clear();
    for (const std::vector<int>& rows : {std::vector<int>{0}, std::vector<int>{0, 1, 2},
                                          std::vector<int>{2, 3}}) {
        r.select(rows);
        CHECK(r.open_menu());
        CHECK(!r.enabled("trackCombineStereo") && !r.enabled("trackSplitMono"));
    }
    // A disabled entry sends nothing, and the model refuses a direct call.
    CHECK(!r.session.foldStereo(QStringLiteral("combine")));
    CHECK(!r.session.foldStereo(QStringLiteral("split")));
    CHECK(r.sent_command.empty());
    return 0;
}

int absent_without_the_capability() {
    api::testing::FakeEngine::Config cfg;
    cfg.tracks = 4;
    Rig r(cfg);
    CHECK(r.start());
    CHECK(!r.model->stereoCombineAvailable());
    r.select({0, 1});
    CHECK(r.open_menu());
    CHECK(named(r.root(), QStringLiteral("trackCombineStereo")) == nullptr);
    CHECK(named(r.root(), QStringLiteral("trackSplitMono")) == nullptr);
    CHECK(named(r.root(), QStringLiteral("trackDuplicate")) != nullptr);
    return 0;
}

int refusal_is_held() {
    api::testing::FakeEngine::Config cfg = with_capability();
    cfg.stereo_combine_refusal = "\"Audio 2\" has a clip with no partner on \"Audio 1\"";
    Rig r(cfg);
    CHECK(r.start());
    const int base = r.model->notices().size();
    r.select({0, 1});
    CHECK(r.open_menu());
    click(r.view, named(r.root(), QStringLiteral("trackCombineStereo")));
    CHECK(QTest::qWaitFor([&]() {
        r.model->tick();
        return r.model->notices().size() > base;
    }));
    const QString held = r.model->notices().last();
    CHECK(held.startsWith(QStringLiteral("Combine to Stereo refused: ")));
    CHECK(held.contains(QStringLiteral("no partner")));
    // Held in the footer's notices, not only on the status line that clears.
    r.model->dismissNotice(r.model->notices().size() - 1);
    CHECK(r.model->notices().size() == base);
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    register_types();
    if (enablement_and_command()) return 1;
    if (absent_without_the_capability()) return 1;
    if (refusal_is_held()) return 1;
    std::printf("ui tracks stereo: ok\n");
    return 0;
}
