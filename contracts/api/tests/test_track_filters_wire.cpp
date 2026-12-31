// SPDX-License-Identifier: GPL-3.0-or-later
//
// The strip filters on the control API (ADR-0371): protocol 123, the
// defaults and clamping an interface applies, the toggle commands in the
// catalog (Interface domain, per track), and a SetMix carrying filters
// through the fake engine: stored, echoed in its document, refused when out
// of range.
#include <cstdio>
#include <string>

#include "sonora/api/fake_engine.h"
#include "sonora/api/messages.h"
#include "sonora/api/track_filters.h"
#include "sonora/command.h"
#include "sonora/model/op_codec.h"

using namespace sonora::api;
using sonora::DispatchResult;
using sonora::api::testing::FakeEngine;

static int failures = 0;
#define CHECK(c)                                                              \
    do {                                                                      \
        if (!(c)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); \
            ++failures;                                                       \
        }                                                                     \
    } while (0)

namespace {

void version_and_defaults() {
    CHECK(kProtocolVersion == 135);
    const TrackFilters d;
    CHECK(!d.hp.enabled && d.hp.freq_hz == 80.0f && d.hp.slope_db == 12);
    CHECK(!d.lp.enabled && d.lp.freq_hz == 12000.0f && d.lp.slope_db == 12);
    TrackFilters wild;
    wild.hp.freq_hz = 1.0f;
    wild.lp.freq_hz = 1e6f;
    wild.lp.slope_db = 48;
    sonora::model::TrackMix m;
    m = with_filters(m, wild);
    CHECK(m.filters.hp.freq_hz == 20.0f && m.filters.lp.freq_hz == 20000.0f);
    CHECK(m.filters.lp.slope_db == 12);
    m = with_filter_toggled(m, true);
    CHECK(m.filters.hp.enabled && !m.filters.lp.enabled);
    m = with_filter_toggled(m, false);
    CHECK(m.filters.lp.enabled);
}

void commands_are_the_interfaces() {
    for (const char* id : {"track.hpf.toggle", "track.lpf.toggle", "track.hpf.set", "track.lpf.set",
                           "track.polarity.toggle", "track.trim"}) {
        const sonora::CommandSpec* spec = sonora::find_command(id);
        CHECK(spec != nullptr);
        if (spec == nullptr) continue;
        CHECK(spec->target == sonora::CommandTarget::Track);
        CHECK(spec->domain == sonora::CommandDomain::Interface);
        CHECK(!sonora::is_engine_command(id));
    }
}

struct Rig {
    FakeEngine engine;
    Inbox in;

    explicit Rig(FakeEngine::Config cfg) : engine(std::move(cfg)) {
        std::string error;
        CHECK(engine.connect(error));
    }

    CommandReply reply_to(uint64_t seq) {
        engine.poll(in);
        for (const CommandReply& c : in.replies) {
            if (c.seq == seq) return c;
        }
        return CommandReply{seq, DispatchResult::UnknownCommand, "no reply"};
    }

    sonora::model::TrackMix mix(std::size_t index) {
        const sonora::model::Snapshot& doc = engine.document();
        return *doc.mix.find(doc.edit->tracks[index]->id);
    }

    DispatchResult apply(const sonora::model::TrackMix& m) {
        ModelRequest r;
        r.action = ModelAction::Apply;
        std::string error;
        if (!sonora::model::encode_operation(sonora::model::SetMix{m}, r.op, error)) {
            return DispatchResult::Failed;
        }
        return reply_to(engine.submit(r)).result;
    }
};

void fake_engine_stores_and_echoes() {
    FakeEngine::Config cfg;
    cfg.tracks = 2;
    Rig rig(cfg);
    CHECK(rig.mix(0).filters.is_default());
    TrackFilters f;
    f.hp = {true, 200.0f, 24};
    f.lp = {true, 2000.0f, 12};
    CHECK(rig.apply(with_filters(rig.mix(0), f)) == DispatchResult::Ok);
    CHECK(rig.mix(0).filters == f);
    CHECK(rig.mix(1).filters.is_default());
    // The input trim and phase travel the same way (ADR-0387).
    sonora::model::TrackMix flipped = rig.mix(0);
    flipped.input_stage = {-3.5f, true};
    CHECK(rig.apply(flipped) == DispatchResult::Ok);
    CHECK(rig.mix(0).input_stage == flipped.input_stage && rig.mix(0).filters == f);
    // Unclamped, out of range: the document refuses, as the engine's does.
    sonora::model::TrackMix bad = rig.mix(1);
    bad.filters.lp.freq_hz = 500.0f;
    CHECK(rig.apply(bad) != DispatchResult::Ok);
    CHECK(rig.mix(1).filters.is_default());
}

}  // namespace

int main() {
    version_and_defaults();
    commands_are_the_interfaces();
    fake_engine_stores_and_echoes();
    if (failures != 0) {
        std::fprintf(stderr, "api_track_filters_wire: %d failed\n", failures);
        return 1;
    }
    std::printf("api_track_filters_wire: passed\n");
    return 0;
}
