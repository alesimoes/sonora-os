// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Drum Trigger under the common harness checks, with a kit of synthetic
// drums loaded. A program of its own, not a suite of sonora-dsp-measure: the
// host fixtures that come with a suite know no kit and expect an external_sc
// switch this processor does not have.
//
//   test_native_drumtrigger_quality QUALITY_JSON [--cpu SECONDS]
#include <cstring>

#include "sonora/measure/measure.h"
#include "support.h"

using namespace dttest;
using namespace sonora;

namespace {

constexpr double kFs = 48000.0;

std::string test_kit() {
    std::vector<dk::Sample> all = {sample_of(kick(kFs, 1.0, 0.2)), sample_of(snare(kFs, 0.5f), dk::Drum::Snare),
                                   sample_of(tom(kFs, 180.0), dk::Drum::HighTom),
                                   sample_of(tom(kFs, 130.0), dk::Drum::MidTom),
                                   sample_of(tom(kFs, 85.0), dk::Drum::FloorTom)};
    return kit_file("quality", all);
}

// Strokes every 60 ms: many samples ring at once and there is always one hit
// being judged, the most this processor ever has to do.
measure::Chans busy_part(double seconds) {
    Signal x(static_cast<std::size_t>(seconds * kFs), 0.0f);
    for (std::size_t at = 480; at < x.size(); at += 2880) add(x, kick(kFs, 0.055), at);
    return {x, x};
}

}  // namespace

int main(int argc, char** argv) {
    CHECK(argc >= 2);
    measure::Args args;
    args.quality_path = argv[1];
    if (argc == 4 && std::strcmp(argv[2], "--cpu") == 0) {
        args.cpu = true;
        args.cpu_seconds = std::atof(argv[3]);
    }
    const std::string kit = test_kit();
    measure::Suite s("drumtrigger", [&] {
        auto p = native::make_drumtrigger();
        std::string error;
        CHECK(p->files()->load(0, kit, error));
        return std::unique_ptr<native::Processor>(std::move(p));
    }, args);
    // Reject off and a low threshold: the harness's noise plays the kit.
    const measure::Config playing = {{"threshold", -40.0f}, {"reject", 0.0f}, {"mix", 80.0f}};
    if (args.cpu) {
        const measure::Chans busy = busy_part(args.cpu_seconds);
        measure::check_cpu_on(s, {{"threshold", -40.0f}}, busy, ", strokes every 60 ms");
        measure::check_cpu_on(s, {{"threshold", -40.0f}, {"retrigger", 10.0f}, {"key_mode", 1.0f}}, busy,
                              ", strokes every 60 ms, veto");
        measure::check_cpu(s, playing, ", noise");
        return s.finish();
    }
    // Mix 0 is the delayed input; what a hit adds is test_trigger.cpp's.
    measure::check_latency(s, {{"aligned", {{"mix", 0.0f}}}, {"live", {{"mix", 0.0f}, {"timing", 0.0f}}}});
    measure::check_nonfinite(s, playing);
    measure::check_reset(s, playing);
    measure::check_denormals(s, playing);
    // No tone fires it here, so only Mix acts on what is heard; every other
    // knob is read when a hit starts.
    measure::check_zipper_at(s, {{"threshold", 0.0f}}, "", -6.0, {"mix"});
    return s.finish();
}
