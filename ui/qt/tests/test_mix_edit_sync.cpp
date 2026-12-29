// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Mix and Edit windows show the same tracks (ADR-0297), in the real QML on
// the offscreen platform:
//
//   - a track hidden from either window is gone from both; Show Only and Show
//     All of a group, from either window's Groups list, leave one visible set;
//   - the Groups list is in the Mix window too, and its eye hides in both;
//   - a strip with no Edit row (an aux bus) is hidden in the Mix window alone;
//   - the group colour is drawn on the name plate in both windows, and absent
//     for a track in no group;
//   - loading the Mix window with ten strips prints no "Unable to assign".
// No wall-clock waits: every step is driven and then drained by tick().
#include <QGuiApplication>
#include <QQuickItem>
#include <QQuickView>
#include <QTest>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

#include "control_adapter.h"
#include "edit_controller.h"
#include "key_router.h"
#include "mix_model.h"
#include "peak_source.h"
#include "register_types.h"
#include "replica_document.h"
#include "send_model.h"
#include "session_model.h"
#include "shell_model.h"
#include "sonora/api/fake_engine.h"
#include "timeline_document.h"
#include "track_views_wiring.h"

using namespace sonora;
using namespace sonora::ui;

#define CHECK(cond)                                                                 \
    do {                                                                            \
        if (!(cond)) {                                                              \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);    \
            return 1;                                                               \
        }                                                                           \
    } while (0)

namespace {

constexpr int kTracks = 10;
constexpr std::uint8_t kMixAttrs =
    model::kGroupVolume | model::kGroupMute | model::kGroupSolo | model::kGroupArm;

int g_unable = 0;
QtMessageHandler g_previous = nullptr;

// The warning is a message, not an error the loader reports: only a handler sees it.
void count_warnings(QtMsgType type, const QMessageLogContext& ctx, const QString& msg) {
    if (msg.contains(QStringLiteral("Unable to assign"))) {
        ++g_unable;
        std::fprintf(stderr, "WARNING %s:%d: %s\n", ctx.file != nullptr ? ctx.file : "?", ctx.line,
                     qPrintable(msg));
    }
    if (g_previous != nullptr) g_previous(type, ctx, msg);
}

struct Rig {
    api::testing::FakeEngine fake{config()};
    ControlAdapter engine{fake};
    ReplicaDocument doc{[this](const api::ModelRequest& r) { return engine.submitModel(r); },
                        make_empty_session(kTracks, 48000)};
    SyntheticPeakSource peaks{48000, 120.0};
    SessionModel session{doc, peaks, true};
    KeyRouter router{KeyMap::built_in_default(), api::testing::FakeEngine::engine_commands(),
                     [this](const std::string& c, const CommandContext& ctx) {
                         return engine.send(c, ctx);
                     }};
    ShellModel shell{engine, router};
    MixModel mixer;
    test::TrackViewsWiring views{session, shell};
    QQuickView view;
    QQuickItem* root = nullptr;

    static api::testing::FakeEngine::Config config() {
        api::testing::FakeEngine::Config c;
        c.tracks = kTracks;
        return c;
    }
    Rig() : mixer(session, MixModel::GainSender(), []() { return 0u; }, true) {
        engine.setModelSink([this](const std::vector<api::ModelUpdate>& u,
                                   const std::vector<api::CommandReply>& r) {
            if (doc.receive(u, r)) session.documentUpdated();
        });
        session.installCommands(router.local());
        views.model.installCommands(router.local());
        router.setSelection([this]() { return session.selectedTrackForCommands(); });
        router.prepare({});
    }
    void settle() {
        for (int i = 0; i < 8; ++i) shell.tick();
    }
    bool load() {
        std::string error;
        if (!engine.connect(error)) return false;
        settle();
        if (!doc.synced()) return false;
        view.resize(1280, 720);
        views.expose(view);
        view.setInitialProperties({{QStringLiteral("shell"), QVariant::fromValue(&shell)},
                                   {QStringLiteral("session"), QVariant::fromValue(&session)},
                                   {QStringLiteral("mixer"), QVariant::fromValue(&mixer)}});
        view.setSource(QUrl(QStringLiteral("qrc:/sonora/qml/Main.qml")));
        for (const auto& e : view.errors()) std::fprintf(stderr, "%s\n", qPrintable(e.toString()));
        if (view.status() != QQuickView::Ready) return false;
        session.setWindow(QStringLiteral("mix"));
        view.show();
        if (!QTest::qWaitForWindowExposed(&view)) return false;
        settle();
        root = view.rootObject();
        return root != nullptr;
    }
    void window(const char* name) {
        session.setWindow(QString::fromLatin1(name));
        settle();
        view.grabWindow();
    }
};

QQuickItem* named(QQuickItem* item, const QString& name) {
    if (item->objectName() == name) return item;
    for (QQuickItem* c : item->childItems()) {
        if (QQuickItem* f = named(c, name)) return f;
    }
    return nullptr;
}

QQuickItem* item(Rig& r, const QString& name) { return named(r.root, name); }

// The Mix strip of track `t` and its Edit header, by what each window shows.
bool strip_shown(Rig& r, int t) {
    QQuickItem* z = item(r, QStringLiteral("faderZone%1").arg(t));
    return z != nullptr && z->parentItem()->isVisible();
}
bool header_shown(Rig& r, int t) {
    QQuickItem* h = item(r, QStringLiteral("trackHeader%1").arg(t));
    return h != nullptr && h->isVisible();
}

std::vector<int> mix_set(Rig& r) {
    r.window("mix");
    std::vector<int> out;
    for (int t = 0; t < kTracks; ++t) if (strip_shown(r, t)) out.push_back(t);
    return out;
}
std::vector<int> edit_set(Rig& r) {
    r.window("edit");
    std::vector<int> out;
    for (int t = 0; t < kTracks; ++t) if (header_shown(r, t)) out.push_back(t);
    return out;
}
using Set = std::vector<int>;
QVariant ints(std::initializer_list<int> v) {
    QVariantList l;
    for (const int i : v) l.append(i);
    return l;
}
Set all_tracks() {
    Set s;
    for (int t = 0; t < kTracks; ++t) s.push_back(t);
    return s;
}
// Both windows show exactly `want`. A header below the Edit window's fold is
// not on screen, so the Edit side is checked on the first rows, which fit.
bool both_show(Rig& r, const Set& want) {
    const Set m = mix_set(r);
    Set e = edit_set(r);
    Set wantEdit;
    for (const int t : want) if (t < 3) wantEdit.push_back(t);
    Set eFirst;
    for (const int t : e) if (t < 3) eFirst.push_back(t);
    return m == want && eFirst == wantEdit;
}

int no_assign_warning() {
    g_unable = 0;
    g_previous = qInstallMessageHandler(count_warnings);
    Rig r;
    const bool loaded = r.load();
    qInstallMessageHandler(g_previous);
    CHECK(loaded);
    CHECK(strip_shown(r, 9));
    CHECK(g_unable == 0);
    std::printf("  no 'Unable to assign' loading the Mix window: ok\n");
    return 0;
}

int shared_visibility() {
    Rig r;
    CHECK(r.load());
    CHECK(both_show(r, all_tracks()));

    // Hide from the Edit window's side (the view model), then from a Mix strip.
    CHECK(r.views.model.setHiddenHeld(1, true));
    CHECK(both_show(r, Set{0, 2, 3, 4, 5, 6, 7, 8, 9}));
    r.window("mix");
    QMetaObject::invokeMethod(item(r, QStringLiteral("mixWindow")),
                              "setStripHidden", Q_ARG(QVariant, QStringLiteral("t2")),
                              Q_ARG(QVariant, true));
    CHECK(r.views.model.hiddenCount() == 2);
    CHECK(both_show(r, Set{0, 3, 4, 5, 6, 7, 8, 9}));

    // Show All from the Mix window's strip list.
    QQuickItem* all = item(r, QStringLiteral("stripsShowAll"));
    CHECK(all != nullptr);
    CHECK(QMetaObject::invokeMethod(all, "clicked", Q_ARG(QVariant, QVariant())));
    CHECK(r.views.model.hiddenCount() == 0 && both_show(r, all_tracks()));

    // Show Only a group, from each window's Groups list: one visible set.
    std::string why;
    CHECK(r.session.controller().group_track_list({0, 1}, "Drums", kMixAttrs, -1, why));
    CHECK(r.session.controller().group_track_list({1, 2}, "Room", kMixAttrs, -1, why));
    r.settle();
    QQuickItem* editList = item(r, QStringLiteral("groupsList"));
    QQuickItem* mixList = item(r, QStringLiteral("mixGroupsList"));
    CHECK(editList != nullptr && mixList != nullptr && editList != mixList);
    CHECK(QMetaObject::invokeMethod(editList, "showOnly", Q_ARG(QVariant, ints({0, 1}))));
    CHECK(both_show(r, Set{0, 1}));
    CHECK(QMetaObject::invokeMethod(mixList, "showOnly", Q_ARG(QVariant, ints({1, 2}))));
    CHECK(both_show(r, Set{1, 2}));

    // Show All, from the Edit window's Track menu command.
    CommandContext none;
    CHECK(r.router.local().dispatch("track.show_all", none) == DispatchResult::Ok);
    CHECK(both_show(r, all_tracks()));

    // The Mix list's eye hides the members in both windows.
    CHECK(QMetaObject::invokeMethod(mixList, "setHidden", Q_ARG(QVariant, ints({0, 1})),
                                    Q_ARG(QVariant, true)));
    CHECK(both_show(r, Set{2, 3, 4, 5, 6, 7, 8, 9}));
    CHECK(QMetaObject::invokeMethod(editList, "setHidden", Q_ARG(QVariant, ints({0, 1})),
                                    Q_ARG(QVariant, false)));
    CHECK(both_show(r, all_tracks()));
    std::printf("  hide, show only, show all, groups list: ok\n");
    return 0;
}

int mix_only_key() {
    Rig r;
    CHECK(r.load());
    SendModel sends{r.doc, r.session};
    sends.newBus();
    r.settle();
    r.window("mix");
    QQuickItem* mix = item(r, QStringLiteral("mixWindow"));
    CHECK(mix != nullptr && mix->property("hiddenIds").isValid());
    // A bus has no Edit row: the key is the Mix window's own.
    QMetaObject::invokeMethod(mix, "setStripHidden", Q_ARG(QVariant, QStringLiteral("a0")),
                              Q_ARG(QVariant, true));
    CHECK(mix->property("hiddenCount").toInt() == 1);
    CHECK(r.views.model.hiddenCount() == 0);
    CHECK(both_show(r, all_tracks()));
    std::printf("  a bus key stays in the Mix window: ok\n");
    return 0;
}

int group_colour_bar() {
    Rig r;
    CHECK(r.load());
    std::string why;
    CHECK(r.session.controller().group_track_list({0, 1}, "Drums", kMixAttrs, -1, why));
    r.settle();
    r.window("edit");
    QQuickItem* eh = item(r, QStringLiteral("headerGroupBar0"));
    CHECK(eh != nullptr && eh->isVisible());
    CHECK(item(r, QStringLiteral("headerGroupBar5")) != nullptr);
    CHECK(!item(r, QStringLiteral("headerGroupBar5"))->isVisible());
    // The track's own name colour is untouched: the plate and the name are not the bar.
    CHECK(eh->width() == 4);
    r.window("mix");
    QQuickItem* ms = item(r, QStringLiteral("stripGroupBar1"));
    CHECK(ms != nullptr && ms->isVisible() && ms->height() == 4);
    CHECK(!item(r, QStringLiteral("stripGroupBar5"))->isVisible());
    CHECK(ms->property("color") == eh->property("color"));
    // The group comes off: no bar in either window.
    CHECK(r.session.controller().dissolve_group(0, why));
    r.settle();
    CHECK(!item(r, QStringLiteral("stripGroupBar1"))->isVisible());
    r.window("edit");
    CHECK(!item(r, QStringLiteral("headerGroupBar0"))->isVisible());
    std::printf("  group colour bar: ok\n");
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    register_types();
    if (no_assign_warning() != 0) return 1;
    if (shared_visibility() != 0) return 1;
    if (mix_only_key() != 0) return 1;
    if (group_colour_bar() != 0) return 1;
    std::printf("ui mix edit sync: all checks passed\n");
    return 0;
}
