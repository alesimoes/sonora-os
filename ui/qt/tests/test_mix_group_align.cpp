// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Mix window keeps one strip geometry when some tracks are in a group: the
// chip row is reserved on every strip (the Master's too) once any track is
// grouped, so pan, inserts, sends, output and the fader zone sit at the same y
// and height on a grouped and an ungrouped strip. With no group anywhere the
// row is absent and the fader is as long as it was; un-grouping gives that back.
#include <QGuiApplication>
#include <QQuickItem>
#include <QQuickView>
#include <QTemporaryDir>
#include <QTest>
#include <cstdio>
#include <string>

#include "control_adapter.h"
#include "insert_model.h"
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

struct Rig {
    api::testing::FakeEngine fake;
    ControlAdapter engine{fake};
    ReplicaDocument doc;
    SyntheticPeakSource peaks{48000, 120.0};
    SessionModel session{doc, peaks, true};
    KeyRouter router{KeyMap::built_in_default(), api::testing::FakeEngine::engine_commands(),
                     [this](const std::string& c, const CommandContext& ctx) {
                         return engine.send(c, ctx);
                     }};
    ShellModel shell{engine, router};
    InsertModel inserts{doc, session};
    SendModel sends{doc, session};
    MixModel mixer;
    QTemporaryDir dir;

    static api::testing::FakeEngine::Config config(int tracks) {
        api::testing::FakeEngine::Config c;
        c.tracks = static_cast<uint32_t>(tracks);
        return c;
    }

    explicit Rig(int tracks)
        : fake(config(tracks)),
          doc([this](const api::ModelRequest& r) { return engine.submitModel(r); },
              make_empty_session(static_cast<uint32_t>(tracks), 48000)),
          mixer(session, MixModel::GainSender(), []() { return 0u; }, true) {
        engine.setModelSink([this](const std::vector<api::ModelUpdate>& u,
                                   const std::vector<api::CommandReply>& r) {
            if (doc.receive(u, r)) session.documentUpdated();
        });
        session.setSessionsDir(dir.path());
        session.installCommands(router.local());
        router.prepare({});
    }
    bool connect() {
        std::string error;
        if (!engine.connect(error)) return false;
        settle();
        return doc.synced();
    }
    void settle() {
        for (int i = 0; i < 8; ++i) shell.tick();
    }
};

QQuickItem* named(QQuickItem* item, const QString& name) {
    if (item->objectName() == name) return item;
    for (QQuickItem* c : item->childItems()) {
        if (QQuickItem* f = named(c, name)) return f;
    }
    return nullptr;
}

// The Mix window of `r`, its root item sized `w` x `h`; null if it did not
// load.
QQuickItem* show_mix(Rig& r, QQuickView& view, int w, int h) {
    // The offscreen screen is smaller than the reference, and a window is
    // clamped to it, so the root item is sized instead: layout is its own.
    view.setResizeMode(QQuickView::SizeViewToRootObject);
    view.setInitialProperties({{QStringLiteral("shell"), QVariant::fromValue(&r.shell)},
                               {QStringLiteral("session"), QVariant::fromValue(&r.session)},
                               {QStringLiteral("inserts"), QVariant::fromValue(&r.inserts)},
                               {QStringLiteral("sends"), QVariant::fromValue(&r.sends)},
                               {QStringLiteral("mixer"), QVariant::fromValue(&r.mixer)}});
    view.setSource(QUrl(QStringLiteral("qrc:/sonora/qml/Main.qml")));
    for (const auto& e : view.errors()) std::fprintf(stderr, "%s\n", qPrintable(e.toString()));
    if (view.status() != QQuickView::Ready) return nullptr;
    r.session.setWindow(QStringLiteral("mix"));
    view.show();
    if (!QTest::qWaitForWindowExposed(&view)) return nullptr;
    r.settle();
    QTest::qWait(50);
    QQuickItem* root = view.rootObject();
    root->setSize(QSizeF(w, h));
    QTest::qWait(50);
    return root;
}

QQuickItem* named(QQuickItem* item, const QString& name) {
    if (item->objectName() == name) return item;
    for (QQuickItem* c : item->childItems()) {
        if (QQuickItem* f = named(c, name)) return f;
    }
    return nullptr;
}

// The Mix window of `r`, its root item sized `w` x `h`; null if it did not
// load.
QQuickItem* show_mix(Rig& r, QQuickView& view, int w, int h) {
    // The offscreen screen is smaller than the reference, and a window is
    // clamped to it, so the root item is sized instead: layout is its own.
    view.setResizeMode(QQuickView::SizeViewToRootObject);
    view.setInitialProperties({{QStringLiteral("shell"), QVariant::fromValue(&r.shell)},
                               {QStringLiteral("session"), QVariant::fromValue(&r.session)},
                               {QStringLiteral("inserts"), QVariant::fromValue(&r.inserts)},
                               {QStringLiteral("sends"), QVariant::fromValue(&r.sends)},
                               {QStringLiteral("mixer"), QVariant::fromValue(&r.mixer)}});
    view.setSource(QUrl(QStringLiteral("qrc:/sonora/qml/Main.qml")));
    for (const auto& e : view.errors()) std::fprintf(stderr, "%s\n", qPrintable(e.toString()));
    if (view.status() != QQuickView::Ready) return nullptr;
    r.session.setWindow(QStringLiteral("mix"));
    view.show();
    if (!QTest::qWaitForWindowExposed(&view)) return nullptr;
    r.settle();
    QTest::qWait(50);
    QQuickItem* root = view.rootObject();
    root->setSize(QSizeF(w, h));
    QTest::qWait(50);
    return root;
}

const char* const kRows[] = {"autoMode", "inserts", "sends", "output", "faderZone"};

QQuickItem* row(QQuickItem* root, const char* kind, int track) {
    return named(root, QString::fromLatin1(kind) + QString::number(track));
}

// The strip's rows as y and height, relative to their strip.
bool measure(QQuickItem* root, int track, QRectF out[5]) {
    for (int i = 0; i < 5; ++i) {
        QQuickItem* it = row(root, kRows[i], track);
        if (it == nullptr) return false;
        QQuickItem* strip = row(root, "faderZone", track)->parentItem();
        out[i] = QRectF(it->mapToItem(strip, QPointF(0, 0)), QSizeF(it->width(), it->height()));
    }
    return true;
}

bool same(const QRectF a[5], const QRectF b[5]) {
    for (int i = 0; i < 5; ++i) {
        if (a[i].y() != b[i].y() || a[i].height() != b[i].height()) return false;
    }
    return true;
}

bool grouped(SessionModel& s) {
    for (const QVariant& t : s.trackGroupTags()) {
        if (!t.toList().isEmpty()) return true;
    }
    return false;
}

int check() {
    Rig r(4);
    CHECK(r.connect());
    QQuickView view;
    QQuickItem* root = show_mix(r, view, 1920, 1080);
    CHECK(root != nullptr);
    QRectF none[5], g0[5], g2[5], m0[5];
    CHECK(measure(root, 0, none));
    const qreal fader0 = none[4].height();
    QQuickItem* bus = named(root, QStringLiteral("busFaderZone"));
    CHECK(bus != nullptr);
    const qreal bus0 = bus->height();

    CHECK(r.session.controller().select_tracks({0, 1}));
    CHECK(r.session.createGroup(QStringLiteral("Bass"), QStringLiteral("mix"),
                                {QStringLiteral("volume"), QStringLiteral("mute")}, -1));
    r.settle();
    QTest::qWait(50);
    CHECK(grouped(r.session));
    QQuickItem* chip = named(root, QStringLiteral("groupTag0"));
    CHECK(chip != nullptr && chip->isVisible());
    CHECK(measure(root, 0, g0));
    CHECK(measure(root, 2, g2));
    // Grouped and ungrouped strips line up, the Master's fader zone too.
    CHECK(same(g0, g2));
    // The Master gives up the same row: its fader is shorter by the same amount.
    CHECK(bus0 - bus->height() == fader0 - g2[4].height());
    // The row costs the same chip height on every strip.
    CHECK(g2[4].height() < fader0);

    CHECK(r.session.deleteGroup(0));
    r.settle();
    QTest::qWait(50);
    CHECK(!grouped(r.session));
    CHECK(measure(root, 0, m0));
    CHECK(same(m0, none));
    CHECK(m0[4].height() == fader0);
    CHECK(bus->height() == bus0);
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    register_types();
    if (check() != 0) return 1;
    std::printf("ui mix group align: all checks passed\n");
    return 0;
}
