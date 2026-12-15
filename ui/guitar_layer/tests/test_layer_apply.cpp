// SPDX-License-Identifier: GPL-3.0-or-later
//
// Placing the render (ADR-0381 §4): the members are the layer's track,
// source, region, bus and routing, in id order; applied as one Compound they
// are one undo step that takes track, bus and region away again; a file that
// is not the render, or a document not rendered, is refused before anything
// is built; and the reopen path names the analyser's sidecar.
#include <map>

#include "layer_test_support.h"
#include "sonora/model/history.h"
#include "sonora/ui_guitar_layer/layer_apply.h"

using namespace sonora;
using namespace sonora::ui_guitar_layer;
namespace model = sonora::model;

namespace {

PlaceTarget target(model::Id output) {
    PlaceTarget t;
    t.output = output;
    t.bus_names = {"Gtr Bus"};
    t.frames = 96000;
    t.channels = 1;
    t.position = 48000;
    t.floating = true;
    return t;
}

int members_in_order_and_one_undo() {
    model::History h{model::new_session(model::SessionSettings{})};
    std::string why;
    model::AddBus guitars;
    guitars.bus = h.current().next_id;
    guitars.name = "Gtr Bus";
    CHECK(h.apply(model::Operation{guitars}, why));
    model::Id next = h.current().next_id;
    std::vector<model::Operation> ops;
    CHECK(build_layer_members(api::testing::fake_rendered_layer(), target(model::kMasterOutput),
                              [&next] { return next++; }, ops, why));
    CHECK(ops.size() == 5);   // the guitar plays into the Master: no bus routing
    CHECK(model::get_if<model::AddTrack>(&ops[0]) && model::get_if<model::AddSource>(&ops[1]) &&
          model::get_if<model::PlaceRegion>(&ops[2]) && model::get_if<model::AddBus>(&ops[3]) &&
          model::get_if<model::SetOutput>(&ops[4]));
    const auto* t = model::get_if<model::AddTrack>(&ops[0]);
    CHECK(t->name == "Gtr Bus Layer" && t->channels == 1);
    CHECK(model::get_if<model::AddBus>(&ops[3])->name == "Gtr Bus Layer Bus");
    CHECK(model::get_if<model::PlaceRegion>(&ops[2])->region.position == 48000);

    // The engine checks the file before it applies; the model's apply is the
    // undo step this test is about.
    model::Compound c;
    for (const model::Operation& op : ops) {
        model::Member m;
        CHECK(model::to_member(op, m));
        c.ops.push_back(m);
    }
    const model::Snapshot before = h.current();
    CHECK(h.apply(model::Operation{c}, why));
    CHECK(h.current().edit->tracks.size() == before.edit->tracks.size() + 1);
    CHECK(h.current().edit->buses.size() == before.edit->buses.size() + 1);
    CHECK(h.undo());
    CHECK(*h.current().edit == *before.edit);
    return 0;
}

int refusals_build_nothing() {
    model::Id next = 10;
    std::vector<model::Operation> ops;
    std::string why;
    CHECK(!build_layer_members(api::testing::fake_layer_analysis(), target(0), [&next] { return next++; }, ops, why));
    CHECK(why.find("not been rendered") != std::string::npos);
    PlaceTarget stereo = target(0);
    stereo.channels = 2;
    CHECK(!build_layer_members(api::testing::fake_rendered_layer(), stereo, [&next] { return next++; }, ops, why));
    PlaceTarget shorter = target(0);
    shorter.frames = 95999;
    CHECK(!build_layer_members(api::testing::fake_rendered_layer(), shorter, [&next] { return next++; }, ops, why));
    CHECK(why.find("not the render") != std::string::npos);
    CHECK(ops.empty() && next == 10);
    return 0;
}

int routed_where_the_guitar_plays() {
    model::Id next = 100;
    std::vector<model::Operation> ops;
    std::string why;
    CHECK(build_layer_members(api::testing::fake_rendered_layer(), target(7), [&next] { return next++; }, ops, why));
    CHECK(ops.size() == 6);
    const auto* bus_out = model::get_if<model::SetOutput>(&ops[4]);
    const auto* track_out = model::get_if<model::SetOutput>(&ops[5]);
    CHECK(bus_out && bus_out->strip == 104 && bus_out->output == 7);
    CHECK(track_out && track_out->strip == 100 && track_out->output == 104);
    return 0;
}

int sidecar_named_as_the_analyser_names_it() {
    CHECK(sidecar_path("/s", "Gtr Bus") == "/s/Audio Files/Gtr Bus Layer.guitarlayer.json");
    CHECK(sidecar_path("/s", "A/B") == "/s/Audio Files/A_B Layer.guitarlayer.json");
    CHECK(sidecar_path("/s", "Gtr Bus", 2) == "/s/Audio Files/Gtr Bus Layer 2.guitarlayer.json");
    return 0;
}

int reopen_reads_the_newest_render() {
    std::map<std::string, std::string> files{{sidecar_path("/s", "Gtr Bus"), "first"},
                                             {sidecar_path("/s", "Gtr Bus", 2), "second"},
                                             {sidecar_path("/s", "Gtr Bus", 3), "third"}};
    const auto read = [&files](const std::string& p, std::string& out) {
        const auto it = files.find(p);
        if (it == files.end()) return false;
        out = it->second;
        return true;
    };
    std::string text;
    CHECK(read_newest_sidecar("/s", "Gtr Bus", read, text) && text == "third");
    CHECK(!read_newest_sidecar("/s", "Other", read, text));
    return 0;
}

}  // namespace

int main() {
    int failed = 0;
    failed += members_in_order_and_one_undo();
    failed += refusals_build_nothing();
    failed += routed_where_the_guitar_plays();
    failed += sidecar_named_as_the_analyser_names_it();
    failed += reopen_reads_the_newest_render();
    std::printf("%s\n", failed == 0 ? "PASS" : "FAIL");
    return failed;
}
