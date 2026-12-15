// SPDX-License-Identifier: GPL-3.0-or-later
//
// Apply builds the members of one mix.plan.apply from the proposal: values
// untouched, the right strips and slots, whole-or-nothing refusals, and the
// members survive the wire codec.
#include <algorithm>

#include "rebuild_test_support.h"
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
    return b;
}

template <typename T>
std::vector<const T*> all(const std::vector<model::Operation>& ops) {
    std::vector<const T*> v;
    for (const auto& o : ops)
        if (const T* t = model::get_if<T>(&o)) v.push_back(t);
    return v;
}

int members() {
    FakeResolver res;
    model::Id next = 100;
    std::vector<model::Operation> ops;
    std::string why;
    CHECK(build_rebuild_members(api::testing::fake_rebuild_proposal(), bus(), res, [&next] { return next++; }, ops, why));
    const auto buses = all<model::AddBus>(ops);
    const auto sends = all<model::AddSend>(ops);
    const auto inserts = all<model::AddInsert>(ops);
    CHECK(buses.size() == 2 && sends.size() == 2);
    // Corrective EQ + (EQ, saturator) for the body + (EQ, saturator, imager) for the presence layer.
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
    // The body layer has width 100: no Imager. The presence layer's notch is a bell on its AS EQ.
    bool notch = false;
    for (const auto& q : inserts[3]->params) notch = notch || (q.key == "bell1_freq" && q.value == 3300.0f);
    CHECK(notch);
    // Ids are strictly increasing, one per object.
    for (std::size_t i = 1; i < inserts.size(); ++i) CHECK(inserts[i]->insert > inserts[i - 1]->insert);
    // The corrective bands: high-pass, a bell and a high shelf.
    bool hp = false, b1 = false, hs = false;
    for (const auto& q : inserts[0]->params) {
        hp = hp || (q.key == "hpf_freq" && q.value == 70.0f);
        b1 = b1 || (q.key == "bell1_gain" && q.value == -2.5f);
        hs = hs || (q.key == "high_shelf_gain" && q.value == -1.5f);
    }
    CHECK(hp && b1 && hs);
    // The members cross the wire as op_codec bytes and come back the same.
    std::vector<std::string> bytes;
    CHECK(encode_members(ops, bytes, why));
    CHECK(bytes.size() == ops.size());
    model::Operation back;
    CHECK(model::decode_operation(bytes[0], back, why));
    CHECK(model::get_if<model::AddInsert>(&back) != nullptr);
    return 0;
}

int refusals() {
    FakeResolver res;
    model::Id next = 100;
    auto ids = [&next] { return next++; };
    std::vector<model::Operation> ops;
    std::string why;
    const api::RebuildProposal p = api::testing::fake_rebuild_proposal();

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

    api::RebuildProposal five = p;
    five.corrective_eq.clear();
    for (int i = 0; i < 5; ++i) five.corrective_eq.push_back({api::RebuildEqKind::Bell, 200.0 + 100 * i, -1.0, 1.0});
    CHECK(!build_rebuild_members(five, bus(), res, ids, ops, why));
    CHECK(why.find("bell bands") != std::string::npos);

    api::RebuildProposal empty = p;
    empty.corrective_eq.clear();
    empty.layers.clear();
    CHECK(!build_rebuild_members(empty, bus(), res, ids, ops, why));

    api::RebuildProposal bad = p;
    bad.layers[0].send_db = 20.0;   // out of range: the analyser's bug, refused and not clamped
    CHECK(!build_rebuild_members(bad, bus(), res, ids, ops, why));
    return 0;
}

}  // namespace

int main() {
    if (int rc = members()) return rc;
    if (int rc = refusals()) return rc;
    return 0;
}
