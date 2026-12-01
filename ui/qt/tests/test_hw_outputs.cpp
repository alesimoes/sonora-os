// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Out chooser lists the device's own outputs (ADR-0273, routing.direct_
// hardware_outputs) on FakeEngine, wired as main() wires it:
//
//   - a device of 12 outputs lists exactly 12 mono entries by the device's
//     names ("Out N" where a name is empty) and 6 stereo pairs, nothing past
//     them; 20 outputs list 20;
//   - picking one is one RouteToHardware, one undo step, for a track and for
//     an aux bus alike, and the strip says "Out 16";
//   - a route on an output the device lacks reads "Out 16 (missing)" with the
//     notice, is never an entry of the list, and clears on a bigger device;
//   - the New Tracks dialog's Out column carries the same entries and a row
//     routed to one makes tracks that play there;
//   - the Mix window hides the implicit bus an Out pick made.
#include <QGuiApplication>
#include <cstdio>
#include <string>
#include <vector>

#include "control_adapter.h"
#include "hw_outputs.h"
#include "key_router.h"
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

#define CHECK(cond)                                                      \
    do {                                                                 \
        if (!(cond)) {                                                   \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, \
                         #cond);                                         \
            return 1;                                                    \
        }                                                                \
    } while (0)

namespace {

struct Rig {
    api::testing::FakeEngine fake;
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
    SendModel sends{doc, session};
    // What the device says now; a test shrinks it to play a device change.
    DeviceOutputs device;
    std::vector<std::string> refused;

    static api::testing::FakeEngine::Config config(uint32_t outputs, std::vector<std::string> names) {
        api::testing::FakeEngine::Config c;
        c.tracks = 4;
        c.outputs = outputs;
        c.output_names = std::move(names);
        return c;
    }

    Rig(uint32_t outputs, std::vector<std::string> names = {}) : fake(config(outputs, std::move(names))) {
        engine.setModelSink([this](const std::vector<api::ModelUpdate>& u,
                                   const std::vector<api::CommandReply>& r) {
            if (doc.receive(u, r)) session.documentUpdated();
        });
        doc.on_refused = [this](const std::string& why) { refused.push_back(why); };
        session.installCommands(router.local());
        router.prepare({});
        sends.setDevice([this]() { return device; });
        session.setDevice([this]() { return device; });
    }

    bool connect() {
        std::string error;
        if (!engine.connect(error)) return false;
        settle();
        device = shell.deviceOutputInfo();
        sends.deviceChanged();
        return doc.synced();
    }
    void settle() {
        for (int i = 0; i < 8; ++i) shell.tick();
    }
    SendController& ctl() { return sends.controller(); }
    const model::Snapshot& engine_doc() { return fake.document(); }
};

int hardware_count(const QVariantList& items, int width) {
    int n = 0;
    for (const QVariant& v : items) n += v.toMap()[QStringLiteral("width")].toInt() == width ? 1 : 0;
    return n;
}

int index_of_hw(const QVariantList& items, int first, int width) {
    for (int i = 0; i < items.size(); ++i) {
        const QVariantMap m = items[i].toMap();
        if (m[QStringLiteral("hw")].toInt() == first && m[QStringLiteral("width")].toInt() == width) return i;
    }
    return -1;
}

int the_list_is_the_devices_outputs_and_no_more() {
    std::vector<std::string> names;
    for (int i = 0; i < 12; ++i) names.push_back(i == 3 ? "" : "Analog " + std::to_string(i + 1));
    Rig r(12, names);
    CHECK(r.connect());
    r.sends.openOutputChooser(0);
    const QVariantList items = r.sends.chooserItems();
    // Output (physical) first, the Main last.
    CHECK(items[0].toMap()[QStringLiteral("section")].toString() == QStringLiteral("output"));
    CHECK(items.last().toMap()[QStringLiteral("name")].toString() == QStringLiteral("Master"));
    CHECK(items.last().toMap()[QStringLiteral("section")].toString() == QStringLiteral("main"));
    CHECK(hardware_count(items, 1) == 12);
    CHECK(hardware_count(items, 2) == 6);
    // Numbers only, whatever names the device gives; nothing past 12.
    CHECK(items[index_of_hw(items, 0, 1)].toMap()[QStringLiteral("name")].toString() == QStringLiteral("Out 1"));
    CHECK(items[index_of_hw(items, 3, 1)].toMap()[QStringLiteral("name")].toString() == QStringLiteral("Out 4"));
    CHECK(index_of_hw(items, 12, 1) < 0 && index_of_hw(items, 11, 1) >= 0);
    CHECK(index_of_hw(items, 10, 2) >= 0 && index_of_hw(items, 11, 2) < 0);
    CHECK(items[index_of_hw(items, 0, 2)].toMap()[QStringLiteral("name")].toString() ==
          QStringLiteral("Out 1-2"));
    for (const QVariant& v : items) CHECK(!v.toMap()[QStringLiteral("name")].toString().contains(QStringLiteral("Analog")));
    // Nothing is greyed: every device entry is a choice.
    for (const QVariant& v : items) CHECK(v.toMap()[QStringLiteral("refusal")].toString().isEmpty());

    // A stereo signal (an aux bus) is offered the pairs first, and a single
    // output is marked as the mono fold it is; a mono track keeps the plain list.
    std::string why;
    CHECK(r.ctl().new_bus(why));
    r.settle();
    r.sends.openOutputChooser(r.ctl().track_count());
    const QVariantList bus_items = r.sends.chooserItems();
    CHECK(bus_items[0].toMap()[QStringLiteral("width")].toInt() == 2);
    CHECK(bus_items[index_of_hw(bus_items, 0, 1)].toMap()[QStringLiteral("name")].toString() ==
          QStringLiteral("Out 1 (mono)"));
    CHECK(bus_items[index_of_hw(bus_items, 0, 2)].toMap()[QStringLiteral("name")].toString() ==
          QStringLiteral("Out 1-2"));
    r.sends.closeChooser();

    Rig big(20);
    CHECK(big.connect());
    big.sends.openOutputChooser(0);
    CHECK(hardware_count(big.sends.chooserItems(), 1) == 20);
    CHECK(hardware_count(big.sends.chooserItems(), 2) == 10);
    return 0;
}

int a_pick_routes_a_track_and_a_bus_in_one_step() {
    Rig r(20);
    std::string why_;
    CHECK(r.connect());
    r.sends.openOutputChooser(0);
    const int at = index_of_hw(r.sends.chooserItems(), 15, 1);
    CHECK(at > 0);
    const int steps = r.session.undoHistoryDepth();
    CHECK(r.sends.chooseItem(at));
    r.settle();
    CHECK(!r.sends.chooserOpen());
    CHECK(r.session.undoHistoryDepth() == steps + 1);
    const model::Snapshot& e = r.engine_doc();
    CHECK(e.edit->buses.size() == 1 && e.edit->buses[0].hardware == 15 && e.edit->buses[0].hardware_width == 1);
    CHECK(e.edit->buses[0].implicit && e.edit->tracks[0]->output == e.edit->buses[0].id);
    const QVariantMap strip = r.sends.strips()[0].toMap();
    CHECK(strip[QStringLiteral("outputLabel")].toString() == QStringLiteral("Out 16"));
    CHECK(strip[QStringLiteral("outputCompact")].toString() == QStringLiteral("16"));
    CHECK(!strip[QStringLiteral("outputMissing")].toBool());
    // The bus an Out pick made is a device output, not an aux input: its
    // strip is marked for the Mix window to skip, and no list offers it.
    CHECK(r.sends.auxes()[0].toMap()[QStringLiteral("implicit")].toBool());
    r.sends.openOutputChooser(1);
    CHECK(r.sends.chooserItems().size() == 1 + 20 + 10);
    r.sends.closeChooser();

    // The current choice is marked; a stereo pair is "1-2".
    r.sends.openOutputChooser(0);
    CHECK(r.sends.chooserItems()[index_of_hw(r.sends.chooserItems(), 15, 1)].toMap()[QStringLiteral("current")].toBool());
    CHECK(r.sends.chooseItem(index_of_hw(r.sends.chooserItems(), 0, 2)));
    r.settle();
    CHECK(r.sends.strips()[0].toMap()[QStringLiteral("outputCompact")].toString() == QStringLiteral("1-2"));
    // The old implicit path went with its last strip (same step).
    CHECK(r.engine_doc().edit->buses.size() == 1);

    // Undo returns it to the Master.
    CHECK(r.doc.undo(why_));
    r.settle();
    CHECK(r.engine_doc().edit->buses[0].hardware == 15);

    // An aux bus routes the same way.
    std::string why;
    CHECK(r.ctl().new_bus(why));
    r.settle();
    const int bus_strip = r.ctl().track_count() + 1;
    r.sends.openOutputChooser(bus_strip);
    CHECK(r.sends.chooseItem(index_of_hw(r.sends.chooserItems(), 7, 1)));
    r.settle();
    // An aux bus is stereo: on one output it is folded to mono, and the strip says so.
    CHECK(r.sends.strips()[bus_strip].toMap()[QStringLiteral("outputLabel")].toString() == QStringLiteral("Out 8 (mono)"));
    return 0;
}

int a_route_the_device_lacks_is_missing_with_a_notice() {
    Rig r(20);
    std::string why_;
    CHECK(r.connect());
    r.sends.openOutputChooser(0);
    CHECK(r.sends.chooseItem(index_of_hw(r.sends.chooserItems(), 15, 1)));
    r.settle();

    // The same session on a 12-output device.
    r.device = DeviceOutputs{12, {}};
    r.sends.deviceChanged();
    const QVariantMap strip = r.sends.strips()[0].toMap();
    CHECK(strip[QStringLiteral("outputLabel")].toString() == QStringLiteral("Out 16 (missing)"));
    CHECK(strip[QStringLiteral("outputCompact")].toString() == QStringLiteral("16 (missing)"));
    CHECK(strip[QStringLiteral("outputMissing")].toBool());
    CHECK(strip[QStringLiteral("outputNotice")].toString().contains(QStringLiteral("not on the connected device")));
    // The route stays in the session, never an entry of the list.
    CHECK(r.engine_doc().edit->buses[0].hardware == 15);
    r.sends.openOutputChooser(0);
    CHECK(hardware_count(r.sends.chooserItems(), 1) == 12);
    CHECK(index_of_hw(r.sends.chooserItems(), 15, 1) < 0);
    // Picking the Master fixes it.
    CHECK(r.sends.chooseItem(0));
    r.settle();
    CHECK(!r.sends.strips()[0].toMap()[QStringLiteral("outputMissing")].toBool());

    // A bigger device clears the mark and the route plays again.
    CHECK(r.doc.undo(why_));
    r.settle();
    r.device = DeviceOutputs{20, {}};
    r.sends.deviceChanged();
    CHECK(!r.sends.strips()[0].toMap()[QStringLiteral("outputMissing")].toBool());
    CHECK(r.sends.strips()[0].toMap()[QStringLiteral("outputLabel")].toString() == QStringLiteral("Out 16"));
    return 0;
}

int the_new_tracks_dialog_lists_and_applies_the_same_outputs() {
    Rig r(12);
    CHECK(r.connect());
    const QVariantList outs = r.session.newTracksOutputs();
    int mono = 0;
    for (const QVariant& v : outs) {
        const QString t = v.toMap()[QStringLiteral("token")].toString();
        mono += t.startsWith(QLatin1Char('h')) && t.endsWith(QLatin1String("w1")) ? 1 : 0;
    }
    CHECK(mono == 12);
    CHECK(r.session.newTracksProblem(QStringLiteral("2:mono:audio:h7w1")).isEmpty());
    CHECK(!r.session.newTracksProblem(QStringLiteral("1:mono:audio:h7")).isEmpty());
    std::string why;
    // The fake engine was started with 4 tracks: make room for two more.
    for (int i = 0; i < 3; ++i) {
        CHECK(r.doc.submit(model::RemoveTrack{r.doc.snapshot().edit->tracks.back()->id}, why));
        r.settle();
    }
    const std::size_t before = r.engine_doc().edit->tracks.size();
    CommandContext ctx;
    ctx.argument = "2:mono:audio:h7w1";
    const DispatchResult got = r.router.local().dispatch("track.new", ctx, why);
    if (got != DispatchResult::Ok) std::fprintf(stderr, "track.new: %s\n", why.c_str());
    CHECK(got == DispatchResult::Ok);
    r.settle();
    for (const std::string& m : r.refused) std::fprintf(stderr, "refused: %s\n", m.c_str());
    r.settle();
    const model::Snapshot& e = r.engine_doc();
    CHECK(e.edit->tracks.size() == before + 2);
    CHECK(e.edit->buses.size() == 1 && e.edit->buses[0].hardware == 7 && e.edit->buses[0].hardware_width == 1);
    int routed = 0;
    for (const auto& t : e.edit->tracks) routed += t->output == e.edit->buses[0].id ? 1 : 0;
    CHECK(routed == 2);
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    register_types();
    if (the_list_is_the_devices_outputs_and_no_more() != 0) return 1;
    if (a_pick_routes_a_track_and_a_bus_in_one_step() != 0) return 1;
    if (a_route_the_device_lacks_is_missing_with_a_notice() != 0) return 1;
    if (the_new_tracks_dialog_lists_and_applies_the_same_outputs() != 0) return 1;
    std::printf("ui hw outputs: all checks passed\n");
    return 0;
}
