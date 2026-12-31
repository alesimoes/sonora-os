// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Master's direct feeders (ADR-0419): a bus, a nested bus, a direct
// track, an aux return, a hardware path, a delete and a reorder, and more
// than the tap holds. Then the service: the list reaches the tap and the
// message names its sources.
#include <chrono>
#include <cstdio>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "sonora/api/balance_analysis.h"
#include "sonora/balance_commands.h"
#include "sonora/balance_sources.h"
#include "sonora/command.h"
#include "sonora/transport.h"

namespace {

using namespace sonora;

int failures = 0;

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++failures;                                                          \
        }                                                                        \
    } while (0)

void add_track(model::EditState& edit, model::Id id, model::Id output = model::kMasterOutput,
               model::TrackKind kind = model::TrackKind::Audio) {
    auto t = std::make_shared<model::TrackEdit>();
    t->id = id;
    t->output = output;
    t->kind = kind;
    edit.tracks.push_back(std::move(t));
}

void add_bus(model::EditState& edit, model::Id id, model::Id output = model::kMasterOutput) {
    model::Bus b;
    b.id = id;
    b.output = output;
    edit.buses.push_back(b);
}

model::Snapshot snapshot(const model::EditState& edit) {
    model::Snapshot s;
    s.edit = std::make_shared<model::EditState>(edit);
    return s;
}

std::vector<uint64_t> ids(const BalanceFeeders& f) {
    std::vector<uint64_t> out;
    for (const BalanceFeeder& b : f.list) out.push_back(b.strip_id);
    return out;
}

void the_routing() {
    model::EditState edit;
    add_bus(edit, 10);        // drums
    add_bus(edit, 11, 10);    // toms, inside drums
    add_bus(edit, 12);        // reverb return
    add_bus(edit, 13);        // a hardware path
    edit.buses.back().hardware = 2;
    add_track(edit, 20, 10);   // into the drum bus
    add_track(edit, 21);       // straight to the Master
    add_track(edit, 22, model::kMasterOutput, model::TrackKind::Midi);

    const BalanceFeeders f = master_feeders(snapshot(edit), 64, 64);
    CHECK(!f.too_many && ids(f) == (std::vector<uint64_t>{10, 12, 21}));
    CHECK(f.list.size() == 3 && f.list[0].strip.kind == TapSource::Bus && f.list[1].strip.index == 2 &&
          f.list[2].strip.kind == TapSource::Track && f.list[2].strip.index == 1);

    // Deleted and reordered: the indices follow.
    edit.buses.erase(edit.buses.begin());
    const BalanceFeeders after = master_feeders(snapshot(edit), 64, 64);
    CHECK(ids(after) == (std::vector<uint64_t>{12, 21}) && after.list[0].strip.index == 1);

    for (model::Id id = 100; id < 140; ++id) add_track(edit, id);
    const BalanceFeeders many = master_feeders(snapshot(edit), 64, 64);
    CHECK(many.too_many && many.list.empty());
}

void the_service_names_them() {
    constexpr uint32_t kRate = 48000, kBlock = 256;
    constexpr uint64_t kPeriod = 1'000'000'000ull / api::kBalanceEventsPerSecond;
    BalanceTap tap;
    tap.prepare(kRate, kBlock, 4, 4);
    Transport transport(kRate);
    BalanceService service(tap, transport, kRate, 4, 4);
    CommandRegistry reg;
    install_balance_commands(reg, service);
    model::EditState edit;
    add_bus(edit, 10);
    service.follow(snapshot(edit));
    CommandContext on;
    on.argument = "on";
    std::string why;
    CHECK(reg.dispatch(api::kCommandBalanceAnalysisSet, on, why) == DispatchResult::Ok);

    api::BalanceSpectra m;
    uint64_t now = 1;
    // Not yet taken up by the audio thread: no source is claimed.
    CHECK(service.due(now, m) && m.sources.empty());
    // One rolling block: the tap adopts the list and sends its chunk.
    transport.set_state(TransportState::Rolling);
    tap.begin_block(true);
    tap.end_mix(kBlock, 1);
    bool named = false;
    // The analyser's own thread takes the chunk up; wait on what it says.
    for (int i = 0; i < 10000 && !named; ++i) {
        now += kPeriod;
        CHECK(service.due(now, m));
        named = m.sources.size() == 1;
        if (!named) std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    CHECK(named && m.sources[0].strip_id == 10 && m.sources[0].kind == api::BalanceSourceKind::Bus);
}

}  // namespace

int main() {
    the_routing();
    the_service_names_them();
    if (failures != 0) {
        std::fprintf(stderr, "%d check(s) failed\n", failures);
        return 1;
    }
    std::puts("balance sources: ok");
    return 0;
}
