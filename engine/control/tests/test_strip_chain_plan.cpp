// SPDX-License-Identifier: GPL-3.0-or-later
//
// Aux and Master insert chains through the plan builder (ADR-0244): an aux
// bus with an active insert, and the Master, ask the resolver for a stereo
// chain past every engine track and get an InsertChain node whose strip
// and chain id name them; their latencies come back in the report; a bus
// chain is never keyed, even when its bus index is a keyed track's engine
// index; an inactive insert makes no chain. And the bus rows the control
// thread sets reach a reader of the state block.
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

#include "sonora/api/state_view.h"
#include "sonora/bus_state_table.h"
#include "sonora/model/history.h"
#include "sonora/model/insert_key.h"
#include "sonora/model/insert_strips.h"
#include "sonora/model/operations.h"
#include "sonora/plan_builder.h"

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            return 1;                                                            \
        }                                                                        \
    } while (0)

namespace {

using namespace sonora::model;
using sonora::ChainStrip;
using sonora::NodeKind;
using sonora::PlaybackPlan;
using sonora::PlanNode;

constexpr Id kVox = 100;
constexpr Id kBus = 200;
constexpr Id kVoxInsert = 300;
constexpr Id kBusInsert = 301;
constexpr Id kMasterInsert = 302;
constexpr uint32_t kEngineTracks = 2;

AddTrack track_op(Id track, Id playlist, const std::string& name) {
    AddTrack op;
    op.track = track;
    op.playlist = playlist;
    op.name = name;
    op.playlist_name = name + ".01";
    op.mix.input.push_back(0);
    return op;
}

AddInsert insert_op(Id strip, Id insert, std::uint8_t slot = 0) {
    AddInsert op;
    op.track = strip;
    op.insert = insert;
    op.slot = slot;
    op.plugin = PluginRef{PluginFormat::Lv2, "urn:sonora:test:verb", "Verb", "1"};
    return op;
}

// Vox, keyed by the bus; the bus with a chain; the Master with a chain.
bool session(History& h, std::string& error) {
    SetInsertKey key;
    key.track = kVox;
    key.insert = kVoxInsert;
    key.key_bus = kBus;
    const bool ok = h.apply(track_op(kVox, 101, "Vox"), error) &&
                    h.apply(AddBus{kBus, "Verb", BusMix{}}, error) &&
                    h.apply(insert_op(kVox, kVoxInsert), error) &&
                    h.apply(insert_op(kBus, kBusInsert, 2), error) &&
                    h.apply(insert_op(kMasterOutput, kMasterInsert, 9), error) && h.apply(key, error);
    if (!ok) std::fprintf(stderr, "session refused: %s\n", error.c_str());
    return ok;
}

sonora::BuildLimits limits() {
    sonora::BuildLimits l;
    l.engine_tracks = kEngineTracks;
    l.max_segments = 64;
    l.max_chunk_slots = 1024;
    l.chunk_frames = 256;
    l.window_frames = 1024;
    l.pool_chunks = 128;
    l.max_delay_frames = 4096;
    l.delay_lines = 8;
    l.max_buses = 2;
    return l;
}

const sonora::SourceSlot kNoSources = [](const Source&, uint32_t&, std::string& e) {
    e = "no source expected";
    return sonora::SlotOutcome::Refused;
};

struct Asked {
    Id id;
    uint32_t engine_track;
    uint16_t channels;
};

const PlanNode* chain_of(const PlaybackPlan& p, ChainStrip strip) {
    for (uint32_t i = 0; i < p.node_count; ++i) {
        if (p.nodes[i].kind == NodeKind::InsertChain && p.nodes[i].strip == strip) return &p.nodes[i];
    }
    return nullptr;
}

int test_bus_and_master_chains_are_bound() {
    History h(new_session(SessionSettings{}));
    std::string error;
    CHECK(session(h, error));
    std::vector<Asked> asked;
    const sonora::ChainResolver bind = [&](const TrackEdit& t, uint32_t engine_track,
                                           sonora::ChainBinding& b) {
        asked.push_back({t.id, engine_track, t.channels});
        b.channel_slot = engine_track;
        b.node_state = engine_track;
        b.param_store = engine_track;
        b.latency_frames = t.id == kBus ? 48 : t.id == kMasterChain ? 16 : 0;
    };
    sonora::PlanContinuity continuity(8);
    PlaybackPlan* plan = nullptr;
    sonora::PlanReport report;
    CHECK(sonora::build_plan(h.current(), limits(), kNoSources, bind, continuity, 1, plan, report, error));
    CHECK(asked.size() == 3);
    CHECK(asked[1].id == kBus && asked[1].engine_track == kEngineTracks && asked[1].channels == 2);
    CHECK(asked[2].id == kMasterChain && asked[2].engine_track == kEngineTracks + 1);
    const PlanNode* bus = chain_of(*plan, ChainStrip::Bus);
    const PlanNode* master = chain_of(*plan, ChainStrip::Master);
    CHECK(bus != nullptr && bus->chain_id == kBus && bus->track == 0 && bus->latency_frames == 48);
    CHECK(master != nullptr && master->chain_id == kMasterChain && master->latency_frames == 16);
    // The bus's index is Vox's engine index, and Vox is keyed by that bus:
    // only Vox hears the key.
    CHECK(bus->key_channels == 0 && bus->input_edge_count == 1);
    const PlanNode* vox = chain_of(*plan, ChainStrip::Track);
    CHECK(vox != nullptr && vox->key_channels == vox->channels && vox->input_edge_count == 2);
    CHECK(report.bus_latency.size() == 1 && report.bus_latency[0] == 48);
    CHECK(report.master_latency == 16);
    CHECK(report.track_latency[0] == 0);
    sonora::destroy_plan(plan);

    // Inactive inserts: no chain on either strip.
    CHECK(h.apply(SetInsertActive{kBusInsert, false}, error));
    CHECK(h.apply(SetInsertActive{kMasterInsert, false}, error));
    asked.clear();
    CHECK(sonora::build_plan(h.current(), limits(), kNoSources, bind, continuity, 2, plan, report, error));
    CHECK(asked.size() == 1);
    CHECK(chain_of(*plan, ChainStrip::Bus) == nullptr && chain_of(*plan, ChainStrip::Master) == nullptr);
    sonora::destroy_plan(plan);
    return 0;
}

// ADR-0012, amendment of 2026-11-29: a strip with no active insert whose
// last chain's host still plays gets a chain node with no channel, latency
// 0, naming that host's channel and node, so the audio thread plays it out
// into the dry signal. The chain resolver is not asked about such a strip.
int test_a_strip_with_no_chain_names_its_tail() {
    History h(new_session(SessionSettings{}));
    std::string error;
    CHECK(session(h, error));
    CHECK(h.apply(SetInsertActive{kVoxInsert, false}, error));
    CHECK(h.apply(SetInsertActive{kBusInsert, false}, error));
    CHECK(h.apply(SetInsertActive{kMasterInsert, false}, error));
    int asked = 0;
    const sonora::ChainResolver bind = [&](const TrackEdit&, uint32_t, sonora::ChainBinding&) { ++asked; };
    bool with_node = true;
    const sonora::TailResolver tails = [&](Id strip, sonora::ChainBinding& b) {
        if (strip != kVox && strip != kBus) return false;
        b.prev_channel_slot = strip == kVox ? 5 : 6;
        b.prev_channel_generation = 7;
        if (with_node) b.node_state = strip == kVox ? 3 : 4;
        return true;
    };
    sonora::PlanContinuity continuity(8);
    PlaybackPlan* plan = nullptr;
    sonora::PlanReport report;
    CHECK(sonora::build_plan(h.current(), limits(), kNoSources, bind, sonora::LaneResolver(), tails,
                             continuity, 1, plan, report, error));
    CHECK(asked == 0);
    const PlanNode* vox = chain_of(*plan, ChainStrip::Track);
    const PlanNode* bus = chain_of(*plan, ChainStrip::Bus);
    CHECK(vox != nullptr && vox->chain_id == kVox && vox->channel_slot == sonora::kNoChannelSlot);
    CHECK(vox->prev_channel_slot == 5 && vox->prev_channel_generation == 7 && vox->node_state == 3);
    CHECK(vox->latency_frames == 0 && vox->param_store == sonora::kNoParamStore);
    CHECK(bus != nullptr && bus->chain_id == kBus && bus->channel_slot == sonora::kNoChannelSlot);
    CHECK(bus->prev_channel_slot == 6 && bus->node_state == 4 && bus->latency_frames == 0);
    CHECK(chain_of(*plan, ChainStrip::Master) == nullptr);
    CHECK(report.bus_latency[0] == 0 && report.track_latency[0] == 0);
    sonora::destroy_plan(plan);

    // A tail with no node to play through is no node at all.
    with_node = false;
    CHECK(sonora::build_plan(h.current(), limits(), kNoSources, bind, sonora::LaneResolver(), tails,
                             continuity, 2, plan, report, error));
    CHECK(chain_of(*plan, ChainStrip::Track) == nullptr && chain_of(*plan, ChainStrip::Bus) == nullptr);
    sonora::destroy_plan(plan);
    return 0;
}

int test_bus_rows_reach_the_state_block() {
    constexpr uint32_t kBuses = 3;
    sonora::api::StateBlockMemory memory(1, kBuses);
    sonora::api::StateWriter writer;
    CHECK(writer.init(memory.data(), memory.bytes(), 1, 1, 1'000'000, kBuses));
    sonora::BusStateTable table(kBuses);
    table.set_bus_count(2);
    table.set_insert_flags(1, 4, sonora::api::kInsertPresent | sonora::api::kInsertRunning);
    table.set_insert_work_refused(1, 4, 3);
    table.set_latency(1, 96);
    table.set_insert_flags(table.master(), 0, sonora::api::kInsertPresent);
    table.set_latency(table.master(), 12);
    // Out of range: ignored.
    table.set_insert_flags(kBuses + 1, 0, 1);
    table.set_insert_flags(0, sonora::api::kInsertSlots, 1);

    std::vector<sonora::api::BusFields> fields(kBuses);
    std::vector<float> peaks(kBuses * sonora::api::kPostPeakSides, 0.5f);
    sonora::api::MixBusFields mix;
    table.fill(mix, fields);
    mix.peaks = peaks.data();
    sonora::api::TransportFields t;
    sonora::api::TrackFields track;
    const float peak = 0.0f;
    writer.publish(t, &track, &peak, nullptr, nullptr, &mix);

    sonora::api::StateView view;
    std::string error;
    CHECK(view.attach(memory.data(), memory.bytes(), error));
    sonora::api::StateFrame f;
    view.frame(f);
    CHECK(f.buses.size() == 2);
    CHECK(f.buses[1].latency_frames == 96 && f.buses[1].inserts[4].present());
    CHECK(f.buses[1].inserts[4].work_refused == 3);
    CHECK(f.master.latency_frames == 12 && f.master.inserts[0].present());
    // The view attached after the publish: a new one.
    writer.publish(t, &track, &peak, nullptr, nullptr, &mix);
    CHECK(view.take_aux_peak(1, 0) == 0.5f);
    return 0;
}

}  // namespace

int main() {
    int failed = 0;
    int run = 0;
    const auto t = [&](int (*f)()) {
        ++run;
        failed += f();
    };
    t(test_bus_and_master_chains_are_bound);
    t(test_a_strip_with_no_chain_names_its_tail);
    t(test_bus_rows_reach_the_state_block);
    if (failed != 0) {
        std::fprintf(stderr, "test_strip_chain_plan: %d of %d failed\n", failed, run);
        return 1;
    }
    std::printf("test_strip_chain_plan: %d passed\n", run);
    return 0;
}
