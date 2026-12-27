// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Root's note map end to end on a fake finder (ADR-0413): the controller over
// a real document. The DI is offered, Analyze, correct a note, Apply writes one
// lane as one undo step; the panel says what is missing; refusals are held; the
// window's own QML loads and no two of its texts overlap.
#include <QGuiApplication>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickItem>
#include <cstdio>

#include "faceplate_words.h"
#include "insert_controller.h"
#include "register_types.h"
#include "root_map_controller.h"
#include "sonora/api/fake_engine.h"
#include "timeline_document.h"

using namespace sonora;
using namespace sonora::ui;
namespace rn = sonora::ui_root_notes;

namespace {

int failures = 0;
#define CHECK(c)                                                              \
    do {                                                                      \
        if (!(c)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d %s\n", __FILE__, __LINE__, #c); \
            ++failures;                                                       \
        }                                                                     \
    } while (0)

api::PluginInfo plugin(const std::string& id, const std::string& name) {
    api::PluginInfo p = api::testing::fake_catalog().front();
    p.format = api::PluginFormat::Lv2;
    p.id = id;
    p.name = name;
    p.inputs = p.outputs = 1;
    return p;
}

struct Rig {
    ModelDocument document{make_empty_session(0, 48000)};
    InsertController inserts{document};
    rn::FakeRootFinder* finder = nullptr;
    rn::FindOutcome outcome;
    std::unique_ptr<RootMapController> c;
    std::string why;

    Rig() {
        api::PluginCatalog catalog;
        catalog.plugins = {plugin("urn:sonora:native:root", "AS Root"), plugin("urn:sonora:native:sub", "AS Sub")};
        inserts.set_catalog(catalog);
        track("Guit L");
        track("Guit L DI");
        CHECK(inserts.add(0, 0, 0, why));
        CHECK(inserts.add(0, 1, 1, why));
        outcome.kind = rn::FindOutcome::Kind::Found;
        outcome.notes = {{48000, 96000, 65.4, 0.9}, {96000, 144000, 82.4, 0.9}, {240000, 288000, 196.0, 0.3}};
        c = std::make_unique<RootMapController>(inserts, [] { return std::string("/session"); }, [this] {
            auto f = std::make_unique<rn::FakeRootFinder>();
            f->outcome = outcome;
            finder = f.get();
            return std::unique_ptr<rn::RootFinder>(std::move(f));
        });
    }
    // A mono track with ten seconds of a file on it.
    void track(const std::string& name) {
        model::AddTrack t;
        t.track = document.reserve_id();
        t.playlist = document.reserve_id();
        t.name = t.playlist_name = name;
        t.mix.input = {0};
        CHECK(document.submit(t, why));
        model::AddSource s;
        s.source.id = document.reserve_id();
        s.source.path = "Audio Files/" + name + ".wav";
        s.source.length = 480000;
        CHECK(document.submit(s, why));
        model::PlaceRegion p;
        p.playlist = t.playlist;
        p.region.id = document.reserve_id();
        p.region.name = name;
        p.region.length = 480000;
        p.region.channels = {{s.source.id, 0}};
        CHECK(document.submit(p, why));
    }
    QVariant view(const char* key) const { return c->view().value(key); }
    void analysed() {
        c->open(0, 0);
        c->analyze();
        c->pollNow();
    }
    std::size_t lane_points() const {
        for (const auto& lane : document.snapshot().edit->tracks[0]->automation)
            if (lane->key == rn::kNoteKey) return lane->points.size();
        return 0;
    }
};

void analyze_correct_apply_undo() {
    Rig r;
    r.c->open(0, 0);
    CHECK(r.view("sources").toList().size() == 2 && r.view("source").toInt() == 1);   // its own DI
    CHECK(!r.view("canApply").toBool());
    r.c->analyze();
    CHECK(r.view("canStop").toBool() && r.finder != nullptr);
    CHECK(r.finder->asked.clips.size() == 1 && r.finder->asked.clips[0].wav == "/session/Audio Files/Guit L DI.wav");
    r.c->pollNow();
    CHECK(r.c->notes().size() == 3 && r.view("canApply").toBool() && r.lane_points() == 0);

    // An octave too high: the octave button puts it right.
    r.c->select(2, false);
    CHECK(r.c->key("octaveDown"));
    CHECK(r.c->notes()[2].toMap().value("semitone").toInt() == rn::semitone_of(98.0));

    r.c->apply();
    CHECK(r.lane_points() > 0 && !r.view("canApply").toBool() && r.view("notice").toString().isEmpty());
    CHECK(r.c->panelState(0, 0).value("ready").toBool());
    CHECK(r.document.undo(r.why));   // one step
    CHECK(r.lane_points() == 0 && !r.c->panelState(0, 0).value("ready").toBool());
}

void the_map_is_read_back() {
    Rig r;
    r.analysed();
    r.c->apply();
    r.c->open(0, 1);   // another plug-in: no map of its own
    CHECK(r.c->notes().isEmpty());
    r.c->open(0, 0);
    CHECK(r.c->notes().size() == 3);
    // An edit not applied is kept when the window is opened again on the same insert.
    r.c->addNote(3.5, -29);
    CHECK(r.c->notes().size() == 4);
    r.c->open(0, 0);
    CHECK(r.c->notes().size() == 4 && r.view("canApply").toBool());
}

void the_panel_says_what_is_missing() {
    Rig r;
    const QVariantMap none = r.c->panelState(0, 0);
    CHECK(none.value("shown").toBool() && !none.value("ready").toBool());
    CHECK(none.value("text").toString().contains("Analyze"));
    CHECK(!r.c->panelState(0, 1).value("shown").toBool());   // AS Sub has no map
    CHECK(!r.c->panelState(0, 5).value("shown").toBool());
    CHECK(!r.c->panelState(-1, -1).value("shown").toBool());
    r.analysed();
    r.c->apply();
    model::SetMix off;
    for (const model::TrackMix& m : r.document.snapshot().mix.tracks)
        if (m.track == r.document.snapshot().edit->tracks[0]->id) off.mix = m;
    off.mix.automation = model::AutomationMode::Off;
    CHECK(r.document.submit(off, r.why));
    CHECK(r.c->panelState(0, 0).value("text").toString().contains("Read"));
}

void a_failure_is_a_held_notice() {
    Rig r;
    r.outcome.kind = rn::FindOutcome::Kind::Failed;
    r.outcome.why = "di.wav: cannot read";
    r.analysed();
    CHECK(r.view("notice").toString().contains("cannot read") && r.c->notes().isEmpty());
    r.c->dismissNotice();
    CHECK(r.view("notice").toString().isEmpty());
    r.outcome = {rn::FindOutcome::Kind::Found, {}, {}};
    r.analysed();
    CHECK(r.view("notice").toString().contains("No notes found"));
    // Stopped: what was there stays, and nothing is claimed.
    Rig s;
    s.c->open(0, 0);
    s.c->analyze();
    s.c->stop();
    s.c->pollNow();
    CHECK(s.c->notes().isEmpty() && s.view("notice").toString().isEmpty() && s.view("canAnalyze").toBool());
}

void the_window_follows_and_nothing_overlaps() {
    Rig r;
    QQmlEngine engine;
    engine.addImportPath(QStringLiteral("qrc:/"));
    QQmlComponent comp(&engine, QUrl(QStringLiteral("qrc:/sonora/qml/RootMapWindow.qml")));
    QVariantMap props;
    props.insert("controller", QVariant::fromValue(static_cast<QObject*>(r.c.get())));
    const std::unique_ptr<QObject> o(comp.createWithInitialProperties(props));
    if (o == nullptr) std::fprintf(stderr, "%s\n", qPrintable(comp.errorString()));
    CHECK(o != nullptr);
    auto* root = qobject_cast<QQuickItem*>(o.get());
    if (root == nullptr) return;
    QMetaObject::invokeMethod(root, "show", Q_ARG(QVariant, QVariant(0)), Q_ARG(QVariant, QVariant(0)));
    QQuickItem* apply = test::named(root, "rootMapApply");
    CHECK(apply != nullptr && !apply->property("available").toBool());
    r.c->analyze();
    r.c->pollNow();
    CHECK(apply != nullptr && apply->property("available").toBool());
    for (const QSizeF size : {QSizeF(1280, 760), QSizeF(960, 760)}) {
        root->setSize(size);
        QCoreApplication::processEvents();
        CHECK(test::overlapping_words(root, root, "the note map") == 0);
    }
    // The longest words the footer gets, with a notice under them.
    r.outcome.kind = rn::FindOutcome::Kind::Failed;
    r.outcome.why = std::string(400, 'w');
    r.c->analyze();
    r.c->pollNow();
    QCoreApplication::processEvents();
    CHECK(test::overlapping_words(root, root, "the note map with a notice") == 0);
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    register_types();
    analyze_correct_apply_undo();
    the_map_is_read_back();
    the_panel_says_what_is_missing();
    a_failure_is_a_held_notice();
    the_window_follows_and_nothing_overlaps();
    if (failures == 0) std::printf("test_ui_root_map: all passed\n");
    return failures == 0 ? 0 : 1;
}
