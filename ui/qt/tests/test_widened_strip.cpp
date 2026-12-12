// SPDX-License-Identifier: GPL-3.0-or-later
//
// ADR-0367 in the Mix window, on FakeEngine wired as main() wires it: a
// widening plug-in is offered to a mono track, its slot shows the "M>S"
// badge and the strip turns stereo (two meter bars, kTrackStereoOut); a
// stereo plug-in is offered after it but not before; after its removal
// neither the badge nor the stereo strip remains.
#include <QGuiApplication>
#include <QTemporaryDir>
#include <cstdio>
#include <string>
#include <vector>

#include "control_adapter.h"
#include "insert_controller.h"
#include "insert_model.h"
#include "key_router.h"
#include "peak_source.h"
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

constexpr int kTracks = 2;

api::PluginInfo plugin(const char* id, const char* name, uint32_t in, uint32_t out, bool widen) {
    api::PluginInfo p;
    p.id = id;
    p.name = name;
    p.vendor = "Sonora";
    p.version = "1.0.0";
    p.categories = {"Delay"};
    p.inputs = in;
    p.outputs = out;
    p.widen = widen;
    p.usable = true;
    return p;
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
    InsertModel inserts{doc, session};
    QTemporaryDir dir;
    int spread = -1, stereo = -1;

    static api::testing::FakeEngine::Config config() {
        api::testing::FakeEngine::Config c;
        c.tracks = kTracks;
        c.plugins.push_back(plugin("urn:sonora:test:spread", "Spread", 1, 2, true));
        c.plugins.push_back(plugin("urn:sonora:test:wide", "Wide", 2, 2, false));
        return c;
    }

    Rig() {
        session.setSessionsDir(dir.path());
        engine.setModelSink([this](const std::vector<api::ModelUpdate>& u,
                                   const std::vector<api::CommandReply>& r) {
            if (doc.receive(u, r)) session.documentUpdated();
        });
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
        if (!engine.connect(error)) return false;
        settle();
        const auto& ps = inserts.controller().plugins();
        for (std::size_t i = 0; i < ps.size(); ++i) {
            if (ps[i].id == "urn:sonora:test:spread") spread = int(i);
            if (ps[i].id == "urn:sonora:test:wide") stereo = int(i);
        }
        return doc.synced() && spread >= 0 && stereo >= 0;
    }
    void settle() {
        for (int i = 0; i < 8; ++i) shell.tick();
    }
    InsertController& ctl() { return inserts.controller(); }
    bool badge(int t, int s) {
        const QVariantMap row = inserts.strips()[t].toMap();
        return row[QStringLiteral("slots")].toList()[s].toMap()[QStringLiteral("widens")].toBool();
    }
};

int widened_strip() {
    Rig r;
    CHECK(r.connect());
    CHECK(r.session.trackChannels(0) == 1);
    CHECK(r.ctl().refusal(r.spread, 0).empty());
    CHECK(!r.ctl().refusal(r.stereo, 0).empty());
    std::string why;
    CHECK(r.ctl().add(0, 1, r.spread, why));
    r.settle();
    CHECK(r.ctl().slot(0, 1).present && r.ctl().slot(0, 1).widens);
    CHECK(r.badge(0, 1));
    CHECK(r.shell.stereoOut().size() == kTracks && r.shell.stereoOut().at(0) && !r.shell.stereoOut().at(1));

    // At the slot after it the chain is stereo; before it, mono.
    r.inserts.openBrowser(0, 3);
    CHECK(r.ctl().refusal(r.stereo, 0).empty());
    r.inserts.closeBrowser();
    r.inserts.openBrowser(0, 0);
    CHECK(!r.ctl().refusal(r.stereo, 0).empty());
    // A second widening insert, before or after, is refused by the engine.
    r.ctl().add(0, 4, r.spread, why);
    r.settle();
    CHECK(!r.ctl().slot(0, 4).present);
    r.inserts.closeBrowser();

    CHECK(r.ctl().remove(0, 1, why));
    r.settle();
    CHECK(!r.ctl().slot(0, 1).present && !r.badge(0, 1));
    CHECK(!r.shell.stereoOut().at(0));
    std::printf("  widened strip: ok\n");
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    register_types();
    if (widened_strip() != 0) {
        std::fprintf(stderr, "test_ui_widened_strip: failed\n");
        return 1;
    }
    std::printf("test_ui_widened_strip: ok\n");
    return 0;
}
