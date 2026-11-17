// SPDX-License-Identifier: GPL-3.0-or-later
//
// Settles the open point of ADR-0263's plan: does RealTimeBounce honour the
// solo flags of the snapshot it is given? It does not. It records the live
// session's master, and reads the snapshot only for the range and the name,
// so a stem's solo copy handed to it still records the whole mix. Real time
// is therefore offered for source=main only, and the server refuses a source
// in real time by name. This test fails the day RealTimeBounce learns to
// honour the solo copy, which is the day that refusal can go.
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <string>
#include <thread>
#include <vector>

#include "bounce_source_rig.h"
#include "sonora/bounce.h"
#include "sonora/bounce_source.h"
#include "sonora/playback_controller.h"

#define CHECK(cond)                                                      \
    do {                                                                 \
        if (!(cond)) {                                                   \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, \
                         #cond);                                         \
            return 1;                                                    \
        }                                                                \
    } while (0)

namespace {

using namespace sonora;
using namespace bounce_source_rig;

// The audio callback, driven by hand so the live session rolls.
struct Driver {
    explicit Driver(Session& s) : s_(s) {
        thread_ = std::thread([this] {
            std::vector<float> l(256), rr(256);
            float* outs[2] = {l.data(), rr.data()};
            uint64_t n = 0;
            while (run_.load()) {
                backend::AudioBlock b{};
                b.outputs = outs;
                b.output_count = 2;
                b.nframes = 256;
                b.frame_time = n++ * 256;
                s_.process(b);
                std::this_thread::sleep_for(std::chrono::microseconds(1500));
            }
        });
    }
    ~Driver() {
        run_.store(false);
        thread_.join();
    }
    Session& s_;
    std::atomic<bool> run_{true};
    std::thread thread_;
};

int real_time_records_the_live_mix_whatever_the_snapshot_solos() {
    Rig r;
    std::string err;
    if (!make_rig(r, "bounce_source_rt", err)) {
        std::fprintf(stderr, "FAIL rig: %s\n", err.c_str());
        return 1;
    }
    const model::Snapshot snap = r.doc->current();

    // The reference: the whole mix, and the stem of track 0 alone, offline.
    api::BounceOptions o;
    o.file = api::BounceFile::Wav;
    o.format = api::BounceFormat::Float32;
    BounceHooks hooks;
    BounceResult res;
    std::vector<float> whole, stem0;
    o.name = "Whole";
    CHECK(bounce_offline(snap, r.dir, o, hooks, res, err));
    CHECK(read_stereo(r.dir + "/" + res.relative_path, whole));
    const Stem stem{"T0", {r.track_id(0)}};
    o.name = "Stem0";
    CHECK(bounce_offline(stem_snapshot(snap, stem), r.dir, o, hooks, res, err));
    CHECK(read_stereo(r.dir + "/" + res.relative_path, stem0));
    CHECK(worst_difference(whole, stem0) > 0.01);   // the two differ, so the test can tell

    r.session->reader().start();
    PlaybackController ctl(*r.session);
    CHECK(ctl.show(snap, err));
    CHECK(ctl.settle(5.0));
    ctl.apply_mix(snap);
    RealTimeBounce rt(*r.session, ctl);
    o.mode = api::BounceMode::RealTime;
    o.start = 0;
    o.end = kLength;
    o.name = "Live";
    bool ended = false, cancelled = false;
    {
        Driver audio(*r.session);
        // Handed the solo copy of track 0 alone.
        CHECK(rt.start(stem_snapshot(snap, stem), r.dir, o, err));
        for (const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(120);
             !ended && std::chrono::steady_clock::now() < until;) {
            ctl.pump();
            ended = rt.poll(res, err, cancelled);
            if (!ended) std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
    }
    CHECK(ended && !cancelled && err.empty());
    std::vector<float> live;
    CHECK(read_stereo(r.dir + "/" + res.relative_path, live));
    // The live mix, not the stem: the solo flags of the snapshot went nowhere.
    CHECK(worst_difference(live, whole) < 2e-3);
    CHECK(worst_difference(live, stem0) > 0.01);
    return 0;
}

}  // namespace

int main() {
    if (real_time_records_the_live_mix_whatever_the_snapshot_solos() != 0) return 1;
    std::puts("bounce_source_rt: ok");
    return 0;
}
