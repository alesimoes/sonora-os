// SPDX-License-Identifier: GPL-3.0-or-later
//
// Apply builds the members of one mix.plan.apply from the proposal: values
// untouched, the right strips and slots, whole-or-nothing refusals, and the
// members survive the wire codec.
#include <algorithm>

#include "rebuild_test_support.h"
#include "sonora/model/match_track.h"
#include "sonora/model/op_codec.h"
#include "sonora/ui_guitar_rebuild/rebuild_apply.h"

using namespace sonora::ui_guitar_rebuild;
using namespace sonora::ui_guitar_rebuild::test;
namespace api = sonora::api;
namespace model = sonora::model;

namespace {

class FakeResolver final : public PluginResolver {
public:
    std::vector<std::string> missing;
    bool resolve(const std::string& id, sonora::ui_tone_match::ResolvedPlugin& out, std::string& why) override {
        if (std::find(missing.begin(), missing.end(), id) != missing.end()) {
            why = "The " + id + " plugin is not installed here; nothing was applied.";
            return false;
        }
        out.ref.id = "urn:sonora:native:" + id;
        out.ref.name = id;
        out.param_keys = {"hpf_on", "hpf_freq", "lpf_on", "lpf_freq", "low_shelf_on", "low_shelf_freq",
                          "low_shelf_gain", "low_shelf_q", "high_shelf_on", "high_shelf_freq", "high_shelf_gain",
                          "high_shelf_q", "bell1_on", "bell1_freq", "bell1_gain", "bell1_q", "bell2_on",
                          "bell2_freq", "bell2_gain", "bell2_q", "bell3_on", "bell3_freq", "bell3_gain", "bell3_q",
                          "bell4_on", "bell4_freq", "bell4_gain", "bell4_q", "drive", "width_mid", "width_high"};
        return true;
    }
};

GuitarBus bus() {
    GuitarBus b;
    b.id = 21;
    b.name = "Guitars";
    b.free_inserts = {2, 3};
    b.free_sends = {0, 1, 4};
    b.bus_names = {"Guitars", "Drums"};
    b.output = 7;               // the bus plays into another bus
    b.render_frames = 1920000;  // read from the rendered file by the caller
    b.render_channels = 2;
    return b;
}

template <typename T>
std::vector<const T*> all(const std::vector<model::Operation>& ops) {
    std::vector<const T*> v;
    for (const auto& o : ops)
        if (const T* t = model::get_if<T>(&o)) v.push_back(t);
    return v;
}

api::RebuildProposal not_rendered() {
    api::RebuildProposal p = api::testing::fake_rebuild_proposal();
    p.render = api::RebuildRender{};
    return p;
}

int the_chain_without_a_render() {
    FakeResolver res;
    model::Id next = 100;
    std::vector<model::Operation> ops;
    std::string why;
    CHECK(build_rebuild_members(not_rendered(), bus(), res, [&next] { return next++; }, ops, why));
    const auto buses = all<model::AddBus>(ops);
    const auto sends = all<model::AddSend>(ops);
    const auto inserts = all<model::AddInsert>(ops);
    CHECK(all<model::AddTrack>(ops).empty() && all<model::AddSource>(ops).empty());
    CHECK(buses.size() == 2 && sends.size() == 2);
    // Corrective EQ (one insert holds a high-pass, two bells and a shelf) + (EQ, saturator) for the body
    // + (EQ, saturator, imager) for the presence layer.
    CHECK(inserts.size() == 6);
    CHECK(inserts[0]->track == 21 && inserts[0]->slot == 2 && inserts[0]->plugin.id == "urn:sonora:native:eq");
    CHECK(buses[0]->name == "Gtr Body" && sends[0]->strip == 21 && sends[0]->bus == buses[0]->bus);
    CHECK(sends[0]->slot == 0 && sends[1]->slot == 1);
    CHECK(sends[0]->mix.level_db == -14.0f && sends[1]->mix.level_db == -10.0f);   // as shown
    CHECK(inserts[1]->track == buses[0]->bus && inserts[1]->slot == 0);
    CHECK(inserts[2]->plugin.id == "urn:sonora:native:saturator" && inserts[2]->slot == 1);
    CHECK(inserts[2]->params.size() == 1 && inserts[2]->params[0].key == "drive" && inserts[2]->params[0].value == 6.0f);
    CHECK(inserts[5]->plugin.id == "urn:sonora:native:imager" && inserts[5]->track == buses[1]->bus);
    CHECK(inserts[5]->params[0].value == 120.0f);
    bool notch = false;   // the presence layer's notch is a bell on its AS EQ
    for (const auto& q : inserts[3]->params) notch = notch || (q.key == "bell1_freq" && q.value == 3300.0f);
    CHECK(notch);
    for (std::size_t i = 1; i < inserts.size(); ++i) CHECK(inserts[i]->insert > inserts[i - 1]->insert);
    bool hp = false, b1 = false, b2 = false, hs = false;
    for (const auto& q : inserts[0]->params) {
        hp = hp || (q.key == "hpf_freq" && q.value == 70.0f);
        b1 = b1 || (q.key == "bell1_gain" && q.value == -2.5f);
        b2 = b2 || (q.key == "bell2_q" && q.value == 18.0f);
        hs = hs || (q.key == "high_shelf_gain" && q.value == -1.5f);
    }
    CHECK(hp && b1 && b2 && hs);
    std::vector<std::string> bytes;   // the members cross the wire as op_codec bytes and come back the same
    CHECK(encode_members(ops, bytes, why));
    CHECK(bytes.size() == ops.size());
    model::Operation back;
    CHECK(model::decode_operation(bytes[0], back, why));
    CHECK(model::get_if<model::AddInsert>(&back) != nullptr);
    return 0;
}

int more_than_four_bells_take_more_inserts() {
    FakeResolver res;
    model::Id next = 100;
    std::vector<model::Operation> ops;
    std::string why;
    api::RebuildProposal p = not_rendered();
    p.layers.clear();
    p.corrective_eq.clear();
    for (int i = 0; i < 9; ++i) p.corrective_eq.push_back({api::RebuildEqKind::Bell, 200.0 + 150 * i, -1.0, 4.0});
    CHECK(api::rebuild_eq_insert_count(p.corrective_eq) == 3);
    GuitarBus b = bus();
    b.free_inserts = {0, 1, 2, 3};
    CHECK(build_rebuild_members(p, b, res, [&next] { return next++; }, ops, why));
    const auto inserts = all<model::AddInsert>(ops);
    CHECK(inserts.size() == 3 && inserts[0]->slot == 0 && inserts[2]->slot == 2);
    CHECK(inserts[2]->params.size() == 4);   // the ninth bell alone
    b.free_inserts = {0, 1};
    CHECK(!build_rebuild_members(p, b, res, [&next] { return next++; }, ops, why));
    CHECK(why.find("Needs 3 free insert slots on Guitars; it has 2") == 0);
    return 0;
}

int a_render_becomes_a_new_track_feeding_the_layers() {
    FakeResolver res;
    model::Id next = 100;
    std::vector<model::Operation> ops;
    std::string why;
    const api::RebuildProposal p = api::testing::fake_rebuild_proposal();
    GuitarBus few = bus();
    few.free_sends.clear();   // the new track has its own free slots
    few.free_inserts.clear(); // and the render holds the bells, so no insert goes on the guitar bus
    CHECK(build_rebuild_members(p, few, res, [&next] { return next++; }, ops, why));
    const auto tracks = all<model::AddTrack>(ops);
    const auto sources = all<model::AddSource>(ops);
    const auto places = all<model::PlaceRegion>(ops);
    const auto routes = all<model::SetOutput>(ops);
    CHECK(tracks.size() == 1 && sources.size() == 1 && places.size() == 1 && routes.size() == 1);
    CHECK(tracks[0]->name == "Gtr Match" && tracks[0]->channels == 2);
    CHECK(sources[0]->source.path == "Audio Files/Gtr Match_01.wav" && sources[0]->source.length == 1920000);
    CHECK(places[0]->playlist == tracks[0]->playlist && places[0]->region.channels.size() == 2);
    CHECK(places[0]->region.channels[0].source == sources[0]->source.id);
    CHECK(routes[0]->strip == tracks[0]->track && routes[0]->output == 7);   // plays where the bus plays
    // The source comes before the region that places it, in one apply.
    std::size_t at_source = 0, at_place = 0;
    for (std::size_t i = 0; i < ops.size(); ++i) {
        if (model::get_if<model::AddSource>(&ops[i])) at_source = i;
        if (model::get_if<model::PlaceRegion>(&ops[i])) at_place = i;
    }
    CHECK(at_source < at_place);
    const auto sends = all<model::AddSend>(ops);
    CHECK(sends.size() == 2 && sends[0]->strip == tracks[0]->track && sends[1]->strip == tracks[0]->track);
    CHECK(sends[0]->slot == 0 && sends[1]->slot == 1);
    CHECK(all<model::AddInsert>(ops).size() == 5);   // layers only: no bells added over the render
    CHECK(tracks[0]->mix.input.size() == 2);
    const auto mutes = all<model::SetBusMix>(ops);   // the bus is kept, muted under the match
    CHECK(mutes.size() == 1 && mutes[0]->mix.bus == few.id && mutes[0]->mix.mute);
    CHECK(tracks[0]->playlist_name == "Gtr Match.01" && places[0]->region.position == 0);
    CHECK(sources[0]->source.format == model::AudioFormat::Float32);
    // An integer file that began at 1 s: the region starts there and the
    // source says Int24, as the engine's proposal builds it.
    GuitarBus late = few;
    late.render_position = 48000;
    late.render_floating = false;
    std::vector<model::Operation> late_ops;
    CHECK(build_rebuild_members(p, late, res, [&next] { return next++; }, late_ops, why));
    CHECK(all<model::PlaceRegion>(late_ops)[0]->region.position == 48000);
    CHECK(all<model::AddSource>(late_ops)[0]->source.format == model::AudioFormat::Int24);
    CHECK(all<model::AddTrack>(late_ops)[0]->name == "Gtr Match");
    // A rendered proposal without a track name breaks the contract
    // (validate_rebuild_proposal) and is refused whole; the shared builder's
    // own fallback name stays for its other callers.
    api::RebuildProposal unnamed = p;
    unnamed.render.track_name.clear();
    std::vector<model::Operation> unnamed_ops;
    CHECK(!build_rebuild_members(unnamed, late, res, [&next] { return next++; }, unnamed_ops, why));
    CHECK(unnamed_ops.empty() && !why.empty());
    model::MatchFile mf;
    mf.path = "Audio Files/x.wav";
    mf.length = 10;
    CHECK(model::match_track_ops(mf, [&next] { return next++; }).track.name == "Gtr Match");
    GuitarBus unread = bus();
    unread.render_frames = 0;   // the file could not be read: refused, never a silent missing region
    CHECK(!build_rebuild_members(p, unread, res, [&next] { return next++; }, ops, why));
    CHECK(why.find("could not be read") != std::string::npos);
    return 0;
}

int refusals() {
    FakeResolver res;
    model::Id next = 100;
    auto ids = [&next] { return next++; };
    std::vector<model::Operation> ops;
    std::string why;
    const api::RebuildProposal p = not_rendered();

    res.missing = {"imager"};
    CHECK(!build_rebuild_members(p, bus(), res, ids, ops, why) && ops.empty());   // nothing half applied
    CHECK(why.find("imager") != std::string::npos);
    res.missing.clear();

    GuitarBus few = bus();
    few.free_sends = {0};
    CHECK(!build_rebuild_members(p, few, res, ids, ops, why));
    CHECK_EQ_STR(why, "Needs 2 free send slots on Guitars; it has 1. Nothing was applied.");

    GuitarBus full = bus();
    full.free_inserts.clear();
    CHECK(!build_rebuild_members(p, full, res, ids, ops, why));
    CHECK(why.find("free insert slot") != std::string::npos);

    GuitarBus dup = bus();
    dup.bus_names.push_back("Gtr Body");
    CHECK(!build_rebuild_members(p, dup, res, ids, ops, why));
    CHECK(why.find("already exists") != std::string::npos);

    api::RebuildProposal empty = p;
    empty.corrective_eq.clear();
    empty.layers.clear();
    empty.render = api::RebuildRender{};
    CHECK(!build_rebuild_members(empty, bus(), res, ids, ops, why));

    api::RebuildProposal bad = p;
    bad.layers[0].send_db = 20.0;   // out of range: the analyser's bug, refused and not clamped
    CHECK(!build_rebuild_members(bad, bus(), res, ids, ops, why));
    return 0;
}

}  // namespace

int main() {
    if (int rc = the_chain_without_a_render()) return rc;
    if (int rc = more_than_four_bells_take_more_inserts()) return rc;
    if (int rc = a_render_becomes_a_new_track_feeding_the_layers()) return rc;
    if (int rc = refusals()) return rc;
    return 0;
}
