// SPDX-License-Identifier: GPL-3.0-or-later
//
// One meter notation across the app (ui.meter_notation, ADR-0298):
//   scale     MeterScale reads meter_model.h: marks, position, zone colours
//   level     a MeterItem fed in dB goes through the same ballistics, with an
//             explicit dt (no clock)
//   labels    LevelMeter: one bar is "M", two are "L" "R", and the tick
//             numbers are the same on every meter
//   strips    a mono and a stereo track, the bus, an aux and the plug-in
//             panel show the same tick set; the labels follow the channels
//   plug-in   the fake plug-in with a stereo input, a mono output and gain
//             reduction; meters that declare nothing fall back to counting
#include <QGuiApplication>
#include <QQuickItem>
#include <QQuickView>
#include <QTemporaryDir>
#include <QTest>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "control_adapter.h"
#include "insert_model.h"
#include "key_router.h"
#include "meter_item.h"
#include "meter_model.h"
#include "meter_scale_object.h"
#include "mix_model.h"
#include "peak_source.h"
#include "register_types.h"
#include "replica_document.h"
#include "send_model.h"
#include "session_model.h"
#include "shell_model.h"
#include "sonora/api/fake_engine.h"
#include "theme.h"
#include "timeline_document.h"

using namespace sonora;
using namespace sonora::ui;

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            return 1;                                                            \
        }                                                                        \
    } while (0)

namespace {

QString k(const char* s) { return QString::fromLatin1(s); }

QQuickItem* named(QQuickItem* item, const QString& name) {
    if (item->objectName() == name) return item;
    for (QQuickItem* c : item->childItems())
        if (QQuickItem* f = named(c, name)) return f;
    return nullptr;
}

void collect(QQuickItem* item, const QString& name, QStringList& out, bool visible_only) {
    if (item->objectName() == name && (!visible_only || item->isVisible()))
        out << item->property("text").toString();
    for (QQuickItem* c : item->childItems()) collect(c, name, out, visible_only);
}

QStringList texts(QQuickItem* under, const char* name, bool visible_only = true) {
    QStringList out;
    collect(under, k(name), out, visible_only);
    return out;
}

QStringList list_of(QQuickItem* item, const char* property) {
    QStringList out;
    for (const QVariant& v : item->property(property).toList()) out << v.toString();
    return out;
}

// The LevelMeter that owns a bar: the bar's parent for the first bar.
QQuickItem* meter_of(QQuickItem* root, const char* bar_name) {
    QQuickItem* bar = named(root, k(bar_name));
    return bar != nullptr ? bar->parentItem() : nullptr;
}

struct Rig {
    api::testing::FakeEngine fake{config()};
    ControlAdapter engine{fake};
    ReplicaDocument doc{[this](const api::ModelRequest& r) { return engine.submitModel(r); },
                        make_empty_session(3, 48000)};
    SyntheticPeakSource peaks{48000, 120.0};
    SessionModel session{doc, peaks, true};
    KeyRouter router{KeyMap::built_in_default(), api::testing::FakeEngine::engine_commands(),
                     [this](const std::string& c, const CommandContext& ctx) { return engine.send(c, ctx); }};
    ShellModel shell{engine, router};
    InsertModel inserts{doc, session};
    SendModel sends{doc, session};
    MixModel mixer{session, MixModel::GainSender(), []() { return 0u; }, true};
    QTemporaryDir dir;
    uint64_t now = 5'000'000'000ull;
    model::Id meters_insert = 0;
    static constexpr int kStereo = 2;

    static api::testing::FakeEngine::Config config() {
        api::testing::FakeEngine::Config c;
        c.tracks = 3;
        c.plugins = api::testing::fake_catalog();
        c.plugins.push_back(api::testing::fake_meter_channel_plugin());
        return c;
    }
    static int meter_plugin_index() { return static_cast<int>(api::testing::fake_catalog().size()); }

    Rig() {
        session.setSessionsDir(dir.path());
        engine.setModelSink([this](const std::vector<api::ModelUpdate>& u, const std::vector<api::CommandReply>& r) {
            if (doc.receive(u, r)) session.documentUpdated();
        });
        ShellModel::PluginSinks sinks;
        sinks.catalog = [this](const api::PluginCatalog& c) { inserts.onCatalog(c); };
        sinks.frame = [this](const EngineFrame& f, bool alive) { inserts.onFrame(f, alive); };
        sinks.telemetry = [this](const api::PluginTelemetry& t) { inserts.onTelemetry(t); };
        shell.setPluginSinks(std::move(sinks));
        inserts.setClock([this] { return now; });
        session.installCommands(router.local());
        router.prepare({});
    }
    void settle() {
        for (int i = 0; i < 8; ++i) shell.tick();
    }
    // Two mono tracks, a stereo one (track 2), a bus and the meters plug-in
    // on track 0.
    bool build() {
        std::string error, why;
        if (!engine.connect(error)) { std::fprintf(stderr, "  rig: connect %s\n", error.c_str()); return false; }
        settle();
        if (!doc.submit(model::RemoveTrack{doc.snapshot().edit->tracks.back()->id}, why)) { std::fprintf(stderr, "  rig: remove %s\n", why.c_str()); return false; }
        settle();
        model::AddTrack add;
        add.track = doc.reserve_id();
        add.name = "Overheads";
        add.playlist = doc.reserve_id();
        add.playlist_name = "Overheads.01";
        add.channels = 2;
        add.mix.input = {0, 1};
        if (!doc.submit(add, why)) { std::fprintf(stderr, "  rig: add %s\n", why.c_str()); return false; }
        settle();
        sends.newBus();
        settle();
        if (!inserts.controller().add(kStereo, 0, meter_plugin_index(), why)) { std::fprintf(stderr, "  rig: insert %s\n", why.c_str()); return false; }
        settle();
        meters_insert = inserts.controller().slot(kStereo, 0).insert;
        std::fprintf(stderr, "  rig: channels %d %d insert %llu\n", session.trackChannels(0),
                     session.trackChannels(kStereo), static_cast<unsigned long long>(meters_insert));
        return session.trackChannels(0) == 1 && session.trackChannels(kStereo) == 2 && meters_insert != kNoId;
    }
};

api::PluginTelemetry frame_for(model::Id insert, uint32_t sequence) {
    api::PluginTelemetry t;
    t.insert = insert;
    t.sequence = sequence;
    return t;
}

QVariantMap meter(const char* id, const char* name, const char* kind, int channel, const char* unit = "dB") {
    QVariantMap m;
    m.insert(k("id"), k(id));
    m.insert(k("name"), k(name));
    m.insert(k("kind"), k(kind));
    m.insert(k("unit"), k(unit));
    m.insert(k("channel"), channel);
    return m;
}

QVariantMap value(double db) {
    QVariantMap v;
    v.insert(k("valid"), true);
    v.insert(k("value"), db);
    v.insert(k("text"), QString::number(db, 'f', 1) + k(" dB"));
    return v;
}

// --- tests -----------------------------------------------------------------

int scale() {
    MeterScale s;
    const QList<qreal> marks = s.marks();
    CHECK(marks.size() == kScaleMarkCount);
    for (int i = 0; i < kScaleMarkCount; ++i) {
        CHECK(marks[i] == static_cast<qreal>(kScaleMarksDb[i]));
        CHECK(s.position(marks[i]) == static_cast<qreal>(dbfs_to_fraction(kScaleMarksDb[i])));
        CHECK(s.yOf(marks[i], 200) == static_cast<qreal>(meter_y_of_db(kScaleMarksDb[i], 200)));
    }
    CHECK(s.position(0.0) == 1.0 && s.position(-60.0) == 0.0);
    CHECK(s.floorDb() == kMeterFloorDb);
    CHECK(s.markText(-18) == k("-18") && s.markText(0) == k("0"));
    // The zones are the bar's: green below amber, amber from -18, red from -6.
    CHECK(s.zoneColour(-30).rgba() == QColor::fromRgba(theme::kMeterGreen).rgba());
    CHECK(s.zoneColour(-18).rgba() == QColor::fromRgba(theme::kMeterAmber).rgba());
    CHECK(s.zoneColour(-7).rgba() == QColor::fromRgba(theme::kMeterAmber).rgba());
    CHECK(s.zoneColour(-6).rgba() == QColor::fromRgba(theme::kMeterRed).rgba());
    // 0 dBFS is the top of the scale, the floor its foot.
    CHECK(meter_y_of_db(0.0f, 200.0f) < meter_y_of_db(-60.0f, 200.0f));
    std::printf("  scale: ok\n");
    return 0;
}

int level_feed() {
    MeterItem m;
    CHECK(!m.ballistics().has_data);
    m.feedDb(-12.0, 0.1);
    CHECK(m.ballistics().has_data && std::fabs(m.ballistics().bar_db - (-12.0f)) < 0.01f);
    // Release is the strips' (20 dB in 1.7 s), driven by the explicit dt.
    m.feedDb(-60.0, 0.5);
    const float fallen = -12.0f - 0.5f * MeterBallistics{}.release_db_per_s;
    CHECK(std::fabs(m.ballistics().bar_db - fallen) < 0.05f);
    // Past full scale latches the clip indicator, which a click clears.
    m.feedDb(3.0, 0.1);
    CHECK(m.ballistics().over);
    m.clearOver();
    CHECK(!m.ballistics().over);
    // Through the properties: valid draws, not valid is "no data".
    MeterItem p;
    p.setLevelValid(true);
    p.setLevelDb(-20.0);
    CHECK(p.ballistics().has_data && std::fabs(p.ballistics().bar_db - (-20.0f)) < 0.01f);
    p.setLevelValid(false);
    CHECK(!p.ballistics().has_data);
    std::printf("  level feed: ok\n");
    return 0;
}

int level_meter_labels() {
    QStringList marks;
    for (float db : kScaleMarksDb) marks << QString::number(static_cast<int>(db));
    for (int channels : {1, 2}) {
        QQuickView view;
        view.setInitialProperties({{k("channels"), channels}, {k("showTicks"), true}});
        view.setSource(QUrl(QStringLiteral("qrc:/sonora/qml/LevelMeter.qml")));
        for (const auto& e : view.errors()) std::fprintf(stderr, "%s\n", qPrintable(e.toString()));
        CHECK(view.status() == QQuickView::Ready);
        view.resize(80, 140);
        view.show();
        CHECK(QTest::qWaitForWindowExposed(&view));
        QQuickItem* root = view.rootObject();
        CHECK(list_of(root, "tickLabels") == marks);
        CHECK(texts(root, "levelTick") == marks);
        CHECK(texts(root, "levelLabel") == (channels == 1 ? QStringList{k("M")} : QStringList{k("L"), k("R")}));
        // Ticks off and labels off draw neither.
        root->setProperty("showTicks", false);
        root->setProperty("showLabels", false);
        CHECK(texts(root, "levelTick").isEmpty() && texts(root, "levelLabel").isEmpty());
    }
    std::printf("  level meter labels: ok\n");
    return 0;
}

int fallback_by_count() {
    struct Case { QVariantList meters; QStringList labels; int groups; };
    const Case cases[] = {
        {{meter("a", "Input", "input", 0)}, {k("M")}, 1},
        {{meter("a", "Input", "input", 0), meter("b", "Input", "input", 0)}, {k("L"), k("R")}, 1},
        {{meter("a", "In 1", "input", 0), meter("b", "In 2", "input", 0), meter("c", "In 3", "input", 0)}, {}, 0},
    };
    for (const Case& c : cases) {
        QVariantMap values;
        for (const QVariant& m : c.meters) values.insert(m.toMap().value(k("id")).toString(), value(-12.0));
        QQuickView view;
        view.setInitialProperties({{k("meters"), c.meters}, {k("values"), values}});
        view.setSource(QUrl(QStringLiteral("qrc:/sonora/qml/PluginLevelMeters.qml")));
        for (const auto& e : view.errors()) std::fprintf(stderr, "%s\n", qPrintable(e.toString()));
        CHECK(view.status() == QQuickView::Ready);
        view.resize(200, 200);
        view.show();
        CHECK(QTest::qWaitForWindowExposed(&view));
        QQuickItem* root = view.rootObject();
        CHECK(root->property("groups").toList().size() == c.groups);
        CHECK(texts(root, "levelLabel") == c.labels);
        // Three of one kind are named rows, never guessed labels: no group
        // takes them.
        if (c.groups == 0) CHECK(root->property("groupedIds").toList().isEmpty());
    }
    // Not dB: not a level, stays a row.
    {
        QVariantList ms{meter("p", "Drive", "input", 0, "%")};
        QQuickView view;
        view.setInitialProperties({{k("meters"), ms}, {k("values"), QVariantMap()}});
        view.setSource(QUrl(QStringLiteral("qrc:/sonora/qml/PluginLevelMeters.qml")));
        CHECK(view.status() == QQuickView::Ready);
        CHECK(view.rootObject()->property("groups").toList().isEmpty());
    }
    std::printf("  fallback by count: ok\n");
    return 0;
}

int gain_reduction_look() {
    QQuickView view;
    view.setInitialProperties({{k("valid"), true}, {k("value"), 6.0}});
    view.setSource(QUrl(QStringLiteral("qrc:/sonora/qml/GainReductionMeter.qml")));
    for (const auto& e : view.errors()) std::fprintf(stderr, "%s\n", qPrintable(e.toString()));
    CHECK(view.status() == QQuickView::Ready);
    view.show();
    CHECK(QTest::qWaitForWindowExposed(&view));
    QQuickItem* root = view.rootObject();
    CHECK(texts(root, "grLabel") == QStringList{k("GR")});
    // Its own 0..24 dB range, in the level meters' tick font.
    CHECK(texts(root, "grTick") == (QStringList{k("0"), k("3"), k("6"), k("10"), k("15"), k("20"), k("24")}));
    std::printf("  gain reduction look: ok\n");
    return 0;
}

int strips_and_panel() {
    Rig r;
    CHECK(r.build());
    QQuickView view;
    view.resize(1400, 900);
    view.setInitialProperties({{k("shell"), QVariant::fromValue(&r.shell)},
                               {k("session"), QVariant::fromValue(&r.session)},
                               {k("inserts"), QVariant::fromValue(&r.inserts)},
                               {k("sends"), QVariant::fromValue(&r.sends)},
                               {k("mixer"), QVariant::fromValue(&r.mixer)}});
    view.setSource(QUrl(QStringLiteral("qrc:/sonora/qml/Main.qml")));
    for (const auto& e : view.errors()) std::fprintf(stderr, "%s\n", qPrintable(e.toString()));
    CHECK(view.status() == QQuickView::Ready);
    r.session.setWindow(k("mix"));
    view.show();
    CHECK(QTest::qWaitForWindowExposed(&view));
    QCoreApplication::processEvents();
    QQuickItem* root = view.rootObject();

    QStringList marks;
    for (float db : kScaleMarksDb) marks << QString::number(static_cast<int>(db));

    QQuickItem* mono = meter_of(root, "mixMeter0");
    QQuickItem* stereo = meter_of(root, "mixMeter2");
    QQuickItem* bus = meter_of(root, "busMeterL");
    QQuickItem* aux = meter_of(root, "auxMeterL0");
    CHECK(mono != nullptr && stereo != nullptr && bus != nullptr && aux != nullptr);
    // One bar and "M" for the mono track; "L" "R" for the stereo track, the
    // bus (the master) and the aux return.
    CHECK(named(root, k("mixMeterR0")) == nullptr && named(root, k("mixMeterR2")) != nullptr);
    CHECK(texts(mono, "levelLabel") == QStringList{k("M")});
    for (QQuickItem* m : {stereo, bus, aux}) CHECK(texts(m, "levelLabel") == (QStringList{k("L"), k("R")}));
    // The same tick numbers on every meter, drawn.
    for (QQuickItem* m : {mono, stereo, bus, aux}) {
        CHECK(list_of(m, "tickLabels") == marks);
        CHECK(texts(m, "levelTick") == marks);
    }

    // The plug-in panel's input and output, from the fake's channel hints.
    r.inserts.openPanel(Rig::kStereo, 0);
    QCoreApplication::processEvents();
    api::PluginTelemetry t = frame_for(r.meters_insert, 1);
    t.meter_mask = 0b1111;
    t.meters = {-12.0f, -9.0f, -20.0f, 3.0f};
    r.inserts.onTelemetry(t);
    QCoreApplication::processEvents();
    QQuickItem* in = named(root, k("pluginLevel_in_l"));
    QQuickItem* out = named(root, k("pluginLevel_out"));
    CHECK(in != nullptr && out != nullptr && in->isVisible() && out->isVisible());
    CHECK(texts(in, "levelLabel") == (QStringList{k("L"), k("R")}));
    CHECK(texts(out, "levelLabel") == QStringList{k("M")});
    CHECK(list_of(in, "tickLabels") == marks && texts(in, "levelTick") == marks);
    CHECK(list_of(out, "tickLabels") == list_of(mono, "tickLabels"));
    // The pair is drawn once: its right meter is no separate row.
    for (const char* id : {"meter_in_l", "meter_in_r", "meter_out"}) {
        QQuickItem* row = named(root, k(id));
        CHECK(row == nullptr || !row->isVisible());
    }
    // Gain reduction stays its own quantity, a labelled row here (no curve).
    QQuickItem* gr = named(root, k("meter_gr"));
    CHECK(gr != nullptr && gr->isVisible() && gr->property("label").toString() == k("GR"));
    std::printf("  strips and panel: ok\n");
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    register_types();
    if (scale() != 0) return 1;
    if (level_feed() != 0) return 1;
    if (level_meter_labels() != 0) return 1;
    if (fallback_by_count() != 0) return 1;
    if (gain_reduction_look() != 0) return 1;
    if (strips_and_panel() != 0) return 1;
    std::printf("ui meter notation: all checks passed\n");
    return 0;
}
