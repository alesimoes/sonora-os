// SPDX-License-Identifier: GPL-3.0-or-later
//
// ADR-0367 on the control side: the descriptor's widen hint, the catalog
// entry of a widening plug-in, the add-insert refusal judged at the slot's
// width, and the plan report's stereo-out tracks.
#include <cstdio>
#include <string>
#include <vector>

#include "../src/insert_width_refusal.h"
#include "../src/plan_builder_width.h"
#include "sonora/insert_shape.h"
#include "sonora/plugin_scanner.h"

using namespace sonora;

namespace {

int failures = 0;

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++failures;                                                          \
        }                                                                        \
    } while (0)

bool mentions(const std::string& text, const char* what) { return text.find(what) != std::string::npos; }

void hint() {
    CHECK(descriptor_widen_hint(R"({"widen":true,"params":[]})"));
    CHECK(!descriptor_widen_hint(R"({"widen":1})"));
    CHECK(!descriptor_widen_hint(R"({"widen":"yes"})"));
    CHECK(!descriptor_widen_hint(R"({"params":[]})"));
    CHECK(!descriptor_widen_hint("{not json"));
    CHECK(!descriptor_widen_hint(""));
}

plugin::probe::Record record(const char* uri, uint32_t in, uint32_t out) {
    plugin::probe::Record r;
    r.uri = uri;
    r.format = "lv2";
    r.audio_in = in;
    r.audio_out = out;
    r.outcome = plugin::probe::Outcome::Ok;
    return r;
}

void catalog() {
    CHECK(catalog_channels(1, 2) == 1);
    CHECK(catalog_channels(2, 2) == 2 && catalog_channels(1, 1) == 2);
    const api::PluginInfo spread = catalog_entry(record("urn:t#spread", 1, 2));
    CHECK(spread.widen && spread.inputs == 1 && spread.outputs == 2);
    // A stereo plug-in without a bundle has no hint.
    CHECK(!catalog_entry(record("urn:t#stereo", 2, 2)).widen);
    CHECK(!catalog_entry(record("urn:t#mono", 1, 1)).widen);
    const api::InsertShape s = record_shape(record("urn:t#spread", 1, 2));
    CHECK(s.inputs == 1 && s.outputs == 2 && api::shape_widens(s));
}

model::Insert insert(model::Id id, uint8_t slot, const char* uri) {
    model::Insert in;
    in.id = id;
    in.slot = slot;
    in.plugin.id = uri;
    in.plugin.name = uri;
    return in;
}

void refusal() {
    PluginScanner::Catalog c;
    c.probes[{"urn:t#spread", 1}] = record("urn:t#spread", 1, 2);
    c.probes[{"urn:t#mono", 2}] = record("urn:t#mono", 1, 1);
    model::TrackEdit t;
    t.channels = 1;
    t.inserts = {insert(10, 0, "urn:t#spread"), insert(11, 1, "urn:t#mono")};
    const api::InsertShape stereo{2, 2, false}, hinted{2, 2, true}, spread{1, 2, false};
    // After the widening insert the chain is stereo: a stereo plug-in fits.
    CHECK(insert_width_refusal(c, t, 2, 0, stereo, "Wide").empty());
    // Before it, the track is mono: refused, as before ADR-0367.
    CHECK(mentions(insert_width_refusal(c, t, 0, 0, stereo, "Wide"), "the track has 1 channel"));
    // A second widening insert is refused after the first ...
    CHECK(mentions(insert_width_refusal(c, t, 3, 0, hinted, "Room"), "already does"));
    // ... and before it, naming the one it would come before.
    const std::string before = insert_width_refusal(c, t, 0, 0, spread, "Spread 2");
    CHECK(mentions(before, "before urn:t#spread"));
    // Replacing the widening insert with another one is no second one.
    CHECK(insert_width_refusal(c, t, 0, 10, hinted, "Room").empty());
    // A stereo track takes the hinted plug-in as a stereo one, never widens.
    t.channels = 2;
    t.inserts.clear();
    CHECK(insert_width_refusal(c, t, 0, 0, hinted, "Room").empty());
    CHECK(!insert_width_refusal(c, t, 0, 0, spread, "Spread").empty());
}

void report() {
    PlanTrack tracks[3];
    tracks[0].engine_track = 0;
    tracks[0].channels = 1;
    tracks[1].engine_track = 2;
    tracks[1].channels = 1;
    tracks[2].engine_track = 1;
    tracks[2].channels = 2;
    PlanNode nodes[2];
    nodes[0].kind = NodeKind::InsertChain;
    nodes[0].strip = ChainStrip::Track;
    nodes[0].track = 1;
    nodes[0].channels = 1;
    nodes[0].out_channels = 2;
    nodes[1].kind = NodeKind::InsertChain;
    nodes[1].strip = ChainStrip::Track;
    nodes[1].track = 2;
    nodes[1].channels = 2;
    nodes[1].out_channels = 2;
    PlaybackPlan plan;
    plan.tracks = tracks;
    plan.track_count = 3;
    plan.nodes = nodes;
    plan.node_count = 2;
    const std::vector<ChainBinding> bindings(3);
    apply_chain_widths(plan, bindings);
    CHECK(plan_track_out(tracks[1]) == 2 && plan_track_out(tracks[0]) == 1);
    const std::vector<uint8_t> out = stereo_out_tracks(plan, 3);
    CHECK((out == std::vector<uint8_t>{0, 0, 1}));
}

}  // namespace

int main() {
    hint();
    catalog();
    refusal();
    report();
    if (failures) {
        std::fprintf(stderr, "%d failure(s)\n", failures);
        return 1;
    }
    std::puts("insert_width: ok");
    return 0;
}
