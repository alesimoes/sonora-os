// SPDX-License-Identifier: GPL-3.0-or-later
//
// Inserts on an aux return and on the Master in the Mix window (ADR-0244),
// on FakeEngine wired as main() wires it: InsertModel's rows are the tracks,
// then each return, then the Master; the chooser refuses a mono plugin on
// them with its reason; add, move between a return and the Master, undo;
// the operation names the bus, or the Master as 0; and a return's meter
// reads its own peaks through the shell's feed.
#include <QGuiApplication>
#include <QTemporaryDir>
#include <cstdio>
#include <string>
#include <vector>

#include "control_adapter.h"
#include "insert_controller.h"
#include "insert_model.h"
#include "key_router.h"
#include "meter_feed.h"
#include "peak_source.h"
#include "recording_adapter.h"
#include "register_types.h"
#include "replica_document.h"
#include "session_model.h"
#include "shell_model.h"
#include "sonora/api/fake_engine.h"
#include "timeline_document.h"

using namespace sonora;
using namespace sonora::ui;

#define CHECK(cond)                                                      \
    do {                                                                 \
        if (!(cond)) {                                                   \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, \
                         #cond);                                         \
            return 1;                                                    \
        }                                                                \
    } while (0)

namespace {

// Catalog indices in the fake's catalog: Gain is mono, Limiter stereo.
constexpr int kGain = 0, kLimiter = 1;
constexpr int kTracks = 4;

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
    InsertModel inserts{doc, session};
    std::vector<std::string> refused;
    QTemporaryDir dir;

    static api::testing::FakeEngine::Config config() {
        api::testing::FakeEngine::Config c;
        c.tracks = kTracks;
        return c;
    }

    Rig() {
        session.setSessionsDir(dir.path());
        engine.setModelSink([this](const std::vector<api::ModelUpdate>& u,
                                   const std::vector<api::CommandReply>& r) {
            if (doc.receive(u, r)) session.documentUpdated();
        });
        doc.on_refused = [this](const std::string& why) { refused.push_back(why); };
        QObject::connect(&session, &SessionModel::refused,
                         [this](const QString& why) { refused.push_back(why.toStdString()); });
        ShellModel::PluginSinks sinks;
        sinks.catalog = [this](const api::PluginCatalog& c) { inserts.onCatalog(c); };
        sinks.fault = [this](uint64_t insert, const std::string& text) { inserts.onFault(insert, text); };
        sinks.frame = [this](const EngineFrame& f, bool alive) { inserts.onFrame(f, alive); };
        shell.setPluginSinks(std::move(sinks));
        session.installCommands(router.local());
        router.prepare({});
    }

    bool connect() {
        std::string error;
        if (!engine.connect(error)) {
            std::fprintf(stderr, "connect: %s\n", error.c_str());
            return false;
        }
        settle();
        return doc.synced();
    }
    void settle() {
        for (int i = 0; i < 8; ++i) shell.tick();
    }
    InsertController& ctl() { return inserts.controller(); }
    const model::EditState& edit() { return *doc.snapshot().edit; }
};

int aux_and_master_rows() {
    Rig r;
    CHECK(r.connect());
    std::string why;
    model::AddBus bus;
    bus.bus = r.doc.reserve_id();
    bus.name = "Verb";
    CHECK(r.doc.submit(bus, why));
    r.settle();
    CHECK(r.edit().buses.size() == 1);

    // Four tracks, the return, the Master.
    const int aux = kTracks;
    const int master = kTracks + 1;
    CHECK(r.ctl().strip_count() == kTracks + 2);
    CHECK(r.inserts.strips().size() == kTracks + 2);
    CHECK(r.ctl().strip_name(aux) == "Verb" && r.ctl().strip_name(master) == "Master");

    // Both are stereo: a mono plugin is refused with the reason.
    CHECK(r.ctl().refusal(kGain, aux).find("stereo") != std::string::npos);
    CHECK(r.ctl().refusal(kLimiter, aux).empty());
    CHECK(r.ctl().refusal(kLimiter, master).empty());

    r.inserts.slotClicked(aux, 2, 0);
    CHECK(r.inserts.browserOpen() && r.inserts.browserTrack() == aux);
    CHECK(r.inserts.choose(kLimiter));
    CHECK(r.ctl().add(master, 9, kLimiter, why));
    r.settle();
    CHECK(r.doc.in_flight() == 0);
    CHECK(r.edit().buses[0].inserts.size() == 1 && r.edit().buses[0].inserts[0].slot == 2);
    CHECK(r.edit().master_inserts.size() == 1 && r.edit().master_inserts[0].slot == 9);
    CHECK(r.ctl().slot(aux, 2).present && r.ctl().slot(master, 9).present);
    const QVariantMap row = r.inserts.strips()[master].toMap();
    CHECK(row[QStringLiteral("slots")].toList()[9].toMap()[QStringLiteral("present")].toBool());
    const model::Id on_aux = r.ctl().slot(aux, 2).insert;
    int t = -1, s = -1;
    CHECK(r.ctl().locate(on_aux, t, s) && t == aux && s == 2);

    // Return to the Master, then undo.
    r.inserts.dropInsert(aux, 2, master, 0, false);
    r.settle();
    CHECK(r.edit().buses[0].inserts.empty() && r.edit().master_inserts.size() == 2);
    CHECK(r.ctl().slot(master, 0).insert == on_aux);
    CHECK(r.session.controller().undo(why));
    r.settle();
    CHECK(r.ctl().slot(aux, 2).insert == on_aux && !r.ctl().slot(master, 0).present);

    // Onto a mono track: refused with both channel counts named.
    r.inserts.dropInsert(aux, 2, 0, 0, false);
    CHECK(!r.refused.empty() && r.refused.back().find("stereo") != std::string::npos);
    std::printf("  aux and Master rows: ok\n");
    return 0;
}

int aux_meter_feed() {
    test::RecordingAdapter rec;
    MeterFeed feed;
    feed.begin_tick();
    float v = -1.0f;
    CHECK(feed.aux(rec, 3, 1, v) && v == 0.0f);
    CHECK(!feed.aux(rec, 3, 2, v));
    CHECK(!feed.aux(rec, MeterFeed::kMaxAux, 0, v));
    std::printf("  aux meter feed: ok\n");
    return 0;
}

}  // namespace

int unknown_latency_is_not_a_delay() {
    Rig r;
    CHECK(r.connect());
    std::string why;
    model::AddBus bus;
    bus.bus = r.doc.reserve_id();
    bus.name = "Verb";
    CHECK(r.doc.submit(bus, why));
    r.settle();
    EngineFrame f;
    f.tracks.resize(kTracks);
    f.buses.resize(1);
    f.buses[0].latency_frames = 0xFFFFFFFFu;
    r.inserts.onFrame(f, true);
    CHECK(r.ctl().track_latency(kTracks) == -1);
    const QVariantMap row = r.inserts.strips()[kTracks].toMap();
    CHECK(row[QStringLiteral("latencyText")].toString() == QStringLiteral("dly –"));
    return 0;
}

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    register_types();
    int failed = 0;
    failed += aux_and_master_rows();
    failed += aux_meter_feed();
    failed += unknown_latency_is_not_a_delay();
    if (failed != 0) {
        std::fprintf(stderr, "test_ui_aux_inserts: %d failed\n", failed);
        return 1;
    }
    std::printf("test_ui_aux_inserts: ok\n");
    return 0;
}
