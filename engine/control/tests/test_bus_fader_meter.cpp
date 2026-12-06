// SPDX-License-Identifier: GPL-3.0-or-later
//
// Owner report "the bus fader and the bus VU do nothing" (plan
// mixer.bus_fader_vu, slice A1): a track plays through an aux bus, fed by a
// send or routed to it by SetOutput, and the Master. Each of SetBusMix, a
// live AuxGain ride and SetMonitorBus at -6 dB must halve the peak the state
// block publishes for that strip, and the peaks must be non-zero at 0 dB.
// A wait counts published ticks (the heartbeat), never wall-clock time.
#include <chrono>
#include <cmath>
#include <cstdio>
#include <thread>

#include "heard_rig.h"
#include "sonora/api/state_view.h"

#define CHECK(cond)                                                                      \
    do {                                                                                 \
        if (!(cond)) {                                                                   \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);         \
            return 1;                                                                    \
        }                                                                                \
    } while (0)

namespace {

namespace model = sonora::model;
namespace api = sonora::api;
using mix_move::Rig;

constexpr float kHalfDb = -6.0206f;
constexpr int kBlocksPerRound = 24;

struct Peaks {
    float aux = 0.0f;
    float master = 0.0f;
};

// Waits until `ticks` more publishes went by; false after a bounded number
// of polls without progress.
bool wait_ticks(Rig& rig, uint64_t ticks) {
    const uint64_t from = rig.engine->state().transport().heartbeat;
    for (int i = 0; i < 600000; ++i) {
        if (rig.engine->state().transport().heartbeat >= from + ticks) return true;
        std::this_thread::sleep_for(std::chrono::microseconds(100));
    }
    return false;
}

// Blocks run, then two publishes, and the peaks taken since the previous
// read.
bool read_round(heard::Player& p, Rig& rig, Peaks& out) {
    for (int i = 0; i < kBlocksPerRound; ++i) {
        if (!p.block()) return false;
    }
    if (!wait_ticks(rig, 2)) return false;
    api::StateView& v = rig.engine->state();
    out.aux = std::fmax(v.take_aux_peak(0, 0), v.take_aux_peak(0, 1));
    out.master = std::fmax(v.take_bus_peak(0), v.take_bus_peak(1));
    return true;
}

// Two rounds, the first thrown away: a publish between the change and the
// first block carries the peak of the audio from before it, and the gain
// ramps in over a few blocks.
bool settled(heard::Player& p, Rig& rig, Peaks& out) {
    return read_round(p, rig, out) && read_round(p, rig, out);
}

bool near_ratio(float got, float base, float want) {
    const float r = got / base;
    const bool ok = base > 0.0f && std::fabs(r - want) < 0.03f;
    if (!ok) std::fprintf(stderr, "  ratio %.4f (peak %.5f of %.5f), want %.2f\n", r, got, base, want);
    return ok;
}

bool live_aux_gain(Rig& rig, uint64_t bus, float linear) {
    api::ParameterChange c;
    c.param = api::ParamId::AuxGain;
    c.id = bus;
    c.value = linear;
    const auto* r = rig.await(rig.engine->send(c));
    if (r == nullptr || r->result != sonora::DispatchResult::Ok) {
        std::fprintf(stderr, "  live AuxGain refused: %s\n", r ? r->message.c_str() : "no reply");
        return false;
    }
    return true;
}

// One aux bus: fed by a send (`routed` false) or the track's output
// (`routed` true); the Master always plays.
int run_case(bool routed) {
    const char* name = routed ? "routed" : "send";
    std::fprintf(stderr, "case: %s\n", name);
    const mix_move::fs::path dir =
        mix_move::fs::temp_directory_path() / (std::string("sonora_bus_fader_") + name);
    mix_move::fs::remove_all(dir);

    model::Id bus = 0;
    model::Id track = 0;
    Rig rig(dir, 1, 600, [&](model::Snapshot& s) {
        track = s.edit->tracks[0]->id;
        bus = s.next_id;
        model::AddBus ab;
        ab.bus = bus;
        ab.name = "Bus";
        model::Snapshot after;
        std::string why;
        if (!model::apply(s, model::Operation{ab}, after, why)) return;
        s = after;
        if (routed) {
            model::SetOutput so;
            so.strip = track;
            so.output = bus;
            if (model::apply(s, model::Operation{so}, after, why)) s = after;
        } else {
            model::AddSend as;
            as.strip = track;
            as.send = s.next_id;
            as.slot = 0;
            as.bus = bus;
            as.mix.level_db = 0.0f;
            if (model::apply(s, model::Operation{as}, after, why)) s = after;
        }
    });
    CHECK(rig.ok);
    CHECK(bus != 0);
    CHECK(rig.roll());
    heard::Player p(rig);

    Peaks base;
    CHECK(settled(p, rig, base));
    std::fprintf(stderr, "  at 0 dB: aux %.5f, master %.5f\n", base.aux, base.master);
    CHECK(base.aux > 0.0f);      // the bus meter is fed
    CHECK(base.master > 0.0f);   // the Master meter is fed

    // A live ride, before any SetBusMix (the fader's drag).
    Peaks now;
    CHECK(live_aux_gain(rig, bus, 0.5f));
    CHECK(settled(p, rig, now));
    CHECK(near_ratio(now.aux, base.aux, 0.5f));   // H3: the live ride is heard

    // The drag comes back to unity; a SetBusMix of the model's own 0 dB
    // would change nothing and so is not the way back.
    CHECK(live_aux_gain(rig, bus, 1.0f));
    CHECK(settled(p, rig, now));
    CHECK(near_ratio(now.aux, base.aux, 1.0f));

    model::BusMix mix;
    mix.bus = bus;
    mix.gain_db = kHalfDb;
    CHECK(rig.apply(model::SetBusMix{mix}));
    CHECK(settled(p, rig, now));
    CHECK(near_ratio(now.aux, base.aux, 0.5f));   // the typed / released value is heard
    const Peaks before_master = now;

    // The Master's fader.
    model::SetMonitorBus mb;
    mb.bus.gain_db = kHalfDb;
    CHECK(rig.apply(mb));
    CHECK(settled(p, rig, now));
    CHECK(near_ratio(now.master, before_master.master, 0.5f));
    return 0;
}

}  // namespace

int main() {
    if (int rc = run_case(false)) return rc;
    if (int rc = run_case(true)) return rc;
    std::printf("bus fader and meter: ok\n");
    return 0;
}
