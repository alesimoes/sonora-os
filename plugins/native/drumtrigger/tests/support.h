// SPDX-License-Identifier: GPL-3.0-or-later
//
// Synthetic drums, kits made of them, and a block renderer that notes every
// hit the meters report. Nobody's recording.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include "sonora/drumkit/kit.h"
#include "sonora/drumkit/kit_file.h"
#include "sonora/dsp/drum_anchor.h"
#include "sonora/native/drumtrigger.h"

#define CHECK(c)                                                    \
    do {                                                            \
        if (!(c)) {                                                 \
            std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); \
            std::exit(1);                                           \
        }                                                           \
    } while (0)

namespace dttest {

namespace dt = sonora::native::drumtrigger;
namespace dk = sonora::drumkit;
using sonora::native::AudioBuffers;
using sonora::native::ProcessorBase;
using Signal = std::vector<float>;

constexpr double kTau = 6.283185307179586;

// A click and a decaying 55 Hz body, peak about -6 dBFS.
inline Signal kick(double fs, double seconds = 0.2, double decay = 0.05) {
    Signal x(static_cast<std::size_t>(seconds * fs));
    for (std::size_t i = 0; i < x.size(); ++i) {
        const double t = static_cast<double>(i) / fs;
        const double attack = std::min(1.0, t / 0.0005);
        x[i] = static_cast<float>(0.4 * attack *
                                  (std::sin(kTau * 55.0 * t) * std::exp(-t / decay) +
                                   0.5 * std::sin(kTau * 2000.0 * t) * std::exp(-t / 0.001)));
    }
    return x;
}

// A tom: a short click and a long body at `hz`, peak about -6 dBFS.
inline Signal tom(double fs, double hz, double seconds = 0.45) {
    Signal x(static_cast<std::size_t>(seconds * fs));
    for (std::size_t i = 0; i < x.size(); ++i) {
        const double t = static_cast<double>(i) / fs;
        x[i] = static_cast<float>(0.4 * std::min(1.0, t / 0.0005) *
                                  (std::sin(kTau * hz * t) * std::exp(-t / 0.12) +
                                   0.4 * std::sin(kTau * 1500.0 * t) * std::exp(-t / 0.002)));
    }
    return x;
}

// Decaying noise, peak about `peak`.
inline Signal snare(double fs, float peak, std::uint32_t seed = 7) {
    Signal x(static_cast<std::size_t>(0.2 * fs));
    std::uint32_t n = seed;
    for (std::size_t i = 0; i < x.size(); ++i) {
        const double t = static_cast<double>(i) / fs;
        n = n * 1664525u + 1013904223u;
        const double v = static_cast<double>(n >> 8) / 8388608.0 - 1.0;
        x[i] = static_cast<float>(peak * std::min(1.0, t / 0.0005) * v * std::exp(-t / 0.04));
    }
    return x;
}

inline void add(Signal& into, const Signal& hit, std::size_t at, float gain = 1.0f) {
    for (std::size_t i = 0; i < hit.size() && at + i < into.size(); ++i) into[at + i] += gain * hit[i];
}

// One sample made from `hit` (at 48 kHz), its anchor measured.
inline dk::Sample sample_of(const Signal& hit, dk::Drum drum = dk::Drum::Kick) {
    dk::Sample s;
    s.drum = drum;
    s.audio = hit;
    Signal scratch(hit.size());
    const auto a = sonora::dsp::find_hit_anchor(hit.data(), hit.size(), dk::kKitRate, scratch.data());
    CHECK(a.found);
    s.anchor_frame = static_cast<float>(a.frame);
    float peak = 0.0f;
    for (float v : hit) peak = std::max(peak, std::fabs(v));
    s.level_db = 20.0f * std::log10(peak);
    return s;
}

// Writes a kit of `samples` under the temporary folder.
inline std::string kit_file(const std::string& name, std::vector<dk::Sample> samples) {
    dk::DrumKit k;
    k.name = name;
    k.samples = std::move(samples);
    const auto path = std::filesystem::temp_directory_path() / ("sonora_drumtrigger_" + name + ".askit");
    std::string error;
    CHECK(dk::write_kit(path.string(), k, error));
    return path.string();
}

struct Setting {
    std::uint32_t index;
    float value;
};

inline std::unique_ptr<ProcessorBase> make(double fs, std::uint32_t max_frames, const std::string& kit,
                                           const std::vector<Setting>& settings) {
    auto p = sonora::native::make_drumtrigger();
    for (const Setting& s : settings) CHECK(p->set_param(s.index, s.value));
    CHECK(p->prepare(fs, max_frames, 1));
    std::string error;
    if (!kit.empty()) CHECK(p->files()->load(0, kit, error));
    return p;
}

struct Result {
    Signal out;
    int triggered = 0;
    int leaked = 0;
};

inline Result render(ProcessorBase& p, const Signal& in, const Signal* key = nullptr, std::uint32_t block = 64) {
    Result r;
    r.out.assign(in.size(), 0.0f);
    float count = 0.0f;
    for (std::size_t at = 0; at < in.size(); at += block) {
        const auto n = static_cast<std::uint32_t>(std::min<std::size_t>(block, in.size() - at));
        const float* ip = in.data() + at;
        const float* kp = key != nullptr ? key->data() + at : nullptr;
        float* op = r.out.data() + at;
        const AudioBuffers io = {&ip, &op, key != nullptr ? &kp : nullptr, 1, key != nullptr ? 1u : 0u, n};
        p.process(io, nullptr, 0, sonora::native::Transport());
        sonora::plugin::TelemetrySnapshot s;
        if (p.telemetry().read(s) && s.meters[dt::kMeterHitCount] != count) {
            count = s.meters[dt::kMeterHitCount];
            const auto kind = static_cast<dt::HitKind>(static_cast<int>(s.meters[dt::kMeterHitKind]));
            if (kind == dt::HitKind::Triggered) ++r.triggered;
            if (kind == dt::HitKind::Leakage) ++r.leaked;
        }
    }
    return r;
}

}  // namespace dttest
