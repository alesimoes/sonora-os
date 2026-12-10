// SPDX-License-Identifier: GPL-3.0-or-later
//
// Managing groups from the Edit and Mix windows (ui.groups.manage, ADR-0287):
//
//   - Edit Group: members added and removed as one undo step; a track that is
//     in another group joins without being refused; fewer than two members is
//     refused and the group stays; a taken name is refused;
//   - Create Group on tracks that are already grouped succeeds;
//   - Show Only hides tracks only and keeps an armed track on screen;
//   - the strips' chips: one per group, two at most and a "+N", a click
//     selecting that group's members and a right-click opening its menu;
//   - a ride on a track in two groups touches every peer once.
// No wall-clock waits: every step is driven and then drained by tick().
#include <QGuiApplication>
#include <QQuickItem>
#include <QQuickView>
#include <QTest>
#include <cstdio>
#include <map>
#include <string>
#include <vector>

#include "control_adapter.h"
#include "edit_controller.h"
#include "key_router.h"
#include "mix_model.h"
#include "peak_source.h"
#include "register_types.h"
#include "replica_document.h"
#include "session_model.h"
#include "shell_model.h"
#include "sonora/api/fake_engine.h"
#include "timeline_document.h"
#include "track_view_model.h"
#include "track_views.h"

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

constexpr std::uint8_t kMixAttrs =
    model::kGroupVolume | model::kGroupMute | model::kGroupSolo | model::kGroupArm;

using Members = std::vector<int>;

const std::vector<model::Group>& groups_of(const ModelDocument& d) { return d.snapshot().edit->groups; }

int edit_group_ops() {
    ModelDocument doc(make_empty_session(5, 48000));
    EditController c(doc);
    std::string why;
    CHECK(c.group_track_list({0, 1}, "Drums", kMixAttrs, -1, why));
    CHECK(c.group_track_list({1, 2}, "Room", kMixAttrs, -1, why));  // track 1 in both: no refusal
    CHECK(c.groups_of_track(1) == Members({0, 1}) && c.groups_of_track(0) == Members({0}));
    CHECK(c.groups_of_track(4).empty());

    // Add a track that is in another group: accepted, one revision.
    std::uint64_t rev = doc.revision();
    CHECK(c.edit_group(0, "", {0, 1, 2}, why));
    CHECK(c.group_members(0) == Members({0, 1, 2}) && doc.revision() == rev + 1);
    CHECK(c.groups_of_track(2) == Members({0, 1}));
    // Remove one.
    CHECK(c.edit_group(0, "", {0, 1}, why) && c.group_members(0) == Members({0, 1}));
    // Rename in the same step.
    rev = doc.revision();
    CHECK(c.edit_group(0, " Kit ", {0, 1, 3}, why));
    CHECK(groups_of(doc)[0].name == "Kit" && c.group_members(0) == Members({0, 1, 3}));
    CHECK(doc.revision() == rev + 1);
    CHECK(c.undo(why) && groups_of(doc)[0].name == "Drums" && c.group_members(0) == Members({0, 1}));

    // Fewer than two members: refused by cause, nothing changes.
    rev = doc.revision();
    CHECK(!c.edit_group(0, "", {0}, why) && why.find("two or more") != std::string::npos);
    CHECK(!c.edit_group(0, "", {}, why));
    CHECK(!c.edit_group(0, "Room", {0, 1}, why) && why.find("already named") != std::string::npos);
    CHECK(!c.edit_group(0, "", {0, 9}, why) && why == "there is no track 10");
    CHECK(!c.edit_group(7, "", {0, 1}, why) && why == "there is no group 8");
    CHECK(doc.revision() == rev && c.group_members(0) == Members({0, 1}));
    // Nothing to change is not a step.
    CHECK(c.edit_group(0, "", {1, 0}, why) && doc.revision() == rev);

    // Create Group from tracks that are already grouped now succeeds.
    CHECK(c.group_tracks(1, 2, "Both", kMixAttrs, why) && groups_of(doc).size() == 3);
    CHECK(c.groups_of_track(1).size() == 3);
    std::printf("  edit group: ok\n");
    return 0;
}

struct World {
    int count = 4;
    std::map<int, bool> armed;
    TrackViewSource source() {
        return {[] { return std::string("s"); }, [this] { return count; },
                [](int i) { return std::uint64_t(10 + i); },
                [](int i) { return "T" + std::to_string(i); },
                [this](int i) { return armed.count(i) != 0 && armed[i]; }};
    }
};

int show_only() {
    World w;
    FakeTrackViewStore st;
    TrackViewModel m(st, w.source());
    std::string kept;
    CHECK(m.hide(0, kept));  // hidden before: Show Only shows it again
    w.armed[3] = true;
    CHECK(m.showOnly({0, 1}, kept));
    CHECK(!m.row(0, 10).hidden && !m.row(1, 11).hidden);
    CHECK(m.row(2, 12).hidden);
    // An armed track is never hidden, and the operator is told which.
    CHECK(!m.row(3, 13).hidden && kept == "T3");
    // A later Show Only moves the window; Show All brings everything back.
    CHECK(m.showOnly({2}, kept));
    CHECK(m.row(0, 10).hidden && !m.row(2, 12).hidden);
    std::string why;
    CHECK(m.showAll(why));
    for (int i = 0; i < 4; ++i) CHECK(!m.row(i, 10 + i).hidden);
    // The held variant notices the armed one.
    QString held;
    QObject::connect(&m, &TrackViewModel::heldNotice, [&](const QString& t) { held = t; });
    CHECK(m.showOnlyHeld({0}) && held.contains(QStringLiteral("T3")));
    std::printf("  show only: ok\n");
    return 0;
}

struct Rig {
    api::testing::FakeEngine fake{config()};
    ControlAdapter engine{fake};
    ReplicaDocument doc{[this](const api::ModelRequest& r) { return engine.submitModel(r); },
                        make_empty_session(4, 48000)};
    SyntheticPeakSource peaks{48000, 120.0};
    SessionModel session{doc, peaks, true};
    KeyRouter router{KeyMap::built_in_default(), api::testing::FakeEngine::engine_commands(),
                     [this](const std::string& c, const CommandContext& ctx) {
                         return engine.send(c, ctx);
                     }};
    ShellModel shell{engine, router};
    MixModel mixer;
    std::vector<api::Gesture> gestures;

    static api::testing::FakeEngine::Config config() {
        api::testing::FakeEngine::Config c;
        c.tracks = 4;
        return c;
    }
    Rig()
        : mixer(session,
                [this](uint32_t t, api::ParamId p, float g, api::Gesture ge) {
                    engine.send_track_param(t, p, g, ge);
                    gestures.push_back(ge);
                },
                []() { return 4u; }, true) {
        engine.setModelSink([this](const std::vector<api::ModelUpdate>& u,
                                   const std::vector<api::CommandReply>& r) {
            if (doc.receive(u, r)) session.documentUpdated();
        });
        session.installCommands(router.local());
        router.setSelection([this]() { return session.selectedTrackForCommands(); });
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

int session_model_and_ride() {
    Rig r;
    CHECK(r.connect());
    std::string why;
    EditController& c = r.session.controller();
    // Drums {0,1,2} and Kick+Bass {0,3}: track 0 is in both.
    CHECK(c.group_track_list({0, 1, 2}, "Drums", kMixAttrs, -1, why));
    CHECK(c.select_tracks({0, 3}));
    CHECK(r.session.createGroup(QStringLiteral("Kick Bass"), QStringLiteral("mix"),
                                {QStringLiteral("volume")}, -1));
    r.settle();
    CHECK(r.session.controller().snapshot().edit->groups.size() == 2);
    const QVariantList tags = r.session.groupsOfTrack(0);
    CHECK(tags.size() == 2 && r.session.groupsOfTrack(3).size() == 1 && r.session.groupsOfTrack(9).isEmpty());
    CHECK(tags[0].toMap()["name"].toString() == QStringLiteral("Drums"));
    CHECK(r.session.trackGroupTags().size() == 4);

    // setGroupMembers: add, then reduce to one is refused and held.
    QString held;
    QObject::connect(&r.session, &SessionModel::heldNotice, [&](const QString& t) { held = t; });
    CHECK(r.session.setGroupMembers(1, {0, 2, 3}) && c.group_members(1) == Members({0, 2, 3}));
    r.settle();
    CHECK(!r.session.setGroupMembers(1, {2}) && held.contains(QStringLiteral("two or more")));
    CHECK(c.group_members(1) == Members({0, 2, 3}));
    CHECK(c.undo(why));
    r.settle();
    CHECK(c.group_members(1) == Members({0, 3}));

    // Select Members of a group.
    CHECK(r.session.selectGroup(1));
    CHECK(c.selected_tracks() == Members({0, 3}));

    // A ride on track 0 touches the leader and each peer of both groups once.
    r.gestures.clear();
    r.mixer.beginRide(0);
    int touches = 0;
    for (const auto g : r.gestures) touches += g == api::Gesture::Touch ? 1 : 0;
    CHECK(touches == 4);
    r.mixer.endRide(0);
    r.settle();
    std::printf("  session model, ride: ok\n");
    return 0;
}

// By the visual tree: findChild would miss items the QML parents elsewhere.
QQuickItem* named(QQuickItem* item, const QString& name) {
    if (item->objectName() == name) return item;
    for (QQuickItem* c : item->childItems()) {
        if (QQuickItem* f = named(c, name)) return f;
    }
    return nullptr;
}

void click(QQuickView& v, QQuickItem* i, Qt::MouseButton b) {
    QTest::mouseClick(&v, b, Qt::NoModifier,
                      i->mapToScene(QPointF(i->width() / 2, i->height() / 2)).toPoint());
}

int qml_chips() {
    Rig r;
    CHECK(r.connect());
    std::string why;
    EditController& c = r.session.controller();
    CHECK(c.group_track_list({0, 1}, "Drums", kMixAttrs, -1, why));
    CHECK(c.group_track_list({0, 2}, "Room", kMixAttrs, -1, why));
    CHECK(c.group_track_list({0, 3}, "Bass", kMixAttrs, -1, why));
    r.settle();

    QQuickView view;
    view.resize(1280, 720);
    view.setInitialProperties({{QStringLiteral("shell"), QVariant::fromValue(&r.shell)},
                               {QStringLiteral("session"), QVariant::fromValue(&r.session)},
                               {QStringLiteral("mixer"), QVariant::fromValue(&r.mixer)}});
    view.setSource(QUrl(QStringLiteral("qrc:/sonora/qml/Main.qml")));
    for (const auto& e : view.errors()) std::fprintf(stderr, "%s\n", qPrintable(e.toString()));
    CHECK(view.status() == QQuickView::Ready);
    r.session.setWindow(QStringLiteral("mix"));
    view.show();
    CHECK(QTest::qWaitForWindowExposed(&view));
    QQuickItem* root = view.rootObject();
    CHECK(root != nullptr);

    // Track 0 is in three groups: two chips and "+1"; track 1 has one.
    QQuickItem* tags0 = named(root, QStringLiteral("groupTag0"));
    CHECK(tags0 != nullptr && tags0->property("groups").toList().size() == 3);
    CHECK(tags0->property("shownCount").toInt() == 2);
    CHECK(tags0->property("folded").toList().size() == 1);
    CHECK(named(tags0, QStringLiteral("groupChipMore")) != nullptr);
    CHECK(named(root, QStringLiteral("groupTag1"))->property("groups").toList().size() == 1);
    CHECK(!named(root, QStringLiteral("groupTag3"))->property("groups").toList().isEmpty());

    // A click on Room's chip selects Room's members and nobody else.
    QQuickItem* room = named(tags0, QStringLiteral("groupChip1"));
    CHECK(room != nullptr);
    click(view, room, Qt::LeftButton);
    r.settle();
    CHECK(c.selected_tracks() == Members({0, 2}));

    // A right-click opens that group's menu, with the new rows.
    click(view, named(tags0, QStringLiteral("groupChip0")), Qt::RightButton);
    QQuickItem* menu = named(view.contentItem(), QStringLiteral("tagGroupMenu"));
    CHECK(menu != nullptr && menu->isVisible());
    CHECK(menu->property("group").toInt() == 0);
    CHECK(named(menu, QStringLiteral("groupShowOnly")) != nullptr);
    CHECK(named(menu, QStringLiteral("groupEdit")) != nullptr);
    // Edit Group is the top line, so it is the quickest to reach.
    QQuickItem* edit_row = named(menu, QStringLiteral("groupEdit"));
    const auto edit_is_first = [&]() {
        for (const char* other : {"groupSelect", "groupShowHide", "groupShowOnly", "groupRename",
                                  "groupSend", "groupSubmix", "groupDelete"}) {
            QQuickItem* o = named(menu, QString::fromLatin1(other));
            if (o == nullptr || !(edit_row->mapToScene(QPointF(0, 0)).y() <
                                  o->mapToScene(QPointF(0, 0)).y())) {
                return false;
            }
        }
        return true;
    };
    // The menu's rows are laid out in the window's polish after the click, not
    // inside it: until then every row sits at y 0, and when the render loop
    // gets there is up to the platform's timers. grabWindow() runs polish,
    // sync and render now, so the layout is done by observable progress, not by
    // waiting; the order of the rows is still what is checked.
    for (int turns = 0; turns < 8 && !edit_is_first(); ++turns) {
        view.grabWindow();
        r.settle();
    }
    if (!edit_is_first()) {
        for (const char* n : {"groupEdit", "groupSelect", "groupShowHide", "groupShowOnly", "groupRename",
                              "groupSend", "groupSubmix", "groupDelete"}) {
            QQuickItem* o = named(menu, QString::fromLatin1(n));
            std::fprintf(stderr, "  %s: %s y=%g\n", n, o ? "found" : "MISSING",
                         o ? o->mapToScene(QPointF(0, 0)).y() : -1.0);
        }
    }
    CHECK(edit_is_first());

    // Edit Group dialog: 'also in' names the other groups, nothing is locked,
    // and one ticked track turns OK into Dissolve.
    QQuickItem* dlg = named(root, QStringLiteral("editGroupDialogHost"));
    CHECK(dlg != nullptr);
    CHECK(QMetaObject::invokeMethod(dlg, "show", Q_ARG(QVariant, 0)));
    CHECK(dlg->isVisible() && !dlg->property("dissolves").toBool());
    QVariant also;
    CHECK(QMetaObject::invokeMethod(dlg, "alsoIn", Q_RETURN_ARG(QVariant, also), Q_ARG(QVariant, 0)));
    CHECK(also.toString() == QStringLiteral("Room, Bass"));
    CHECK(QMetaObject::invokeMethod(dlg, "toggle", Q_ARG(QVariant, 1)));
    CHECK(dlg->property("dissolves").toBool());
    CHECK(QMetaObject::invokeMethod(dlg, "toggle", Q_ARG(QVariant, 2)));
    CHECK(!dlg->property("dissolves").toBool());
    CHECK(QMetaObject::invokeMethod(dlg, "apply"));
    r.settle();
    CHECK(c.group_members(0) == Members({0, 2}) && !dlg->isVisible());
    std::printf("  qml chips and dialog: ok\n");
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    register_types();
    if (edit_group_ops() != 0) return 1;
    if (show_only() != 0) return 1;
    if (session_model_and_ride() != 0) return 1;
    if (qml_chips() != 0) return 1;
    std::printf("ui group manage: all checks passed\n");
    return 0;
}
