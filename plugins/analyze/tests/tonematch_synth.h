// SPDX-License-Identifier: GPL-3.0-or-later
//
// Synthetic material for the tonematch tests (ADR-0309, plan §7): a free,
// seeded "guitar" DI (Karplus-Strong plucks, K. Karplus and A. Strong,
// Computer Music Journal 7(2), 1983), a seeded drum-and-bass bed, a WAV
// writer for the command's tests, and the helper that makes a target by
// passing a DI through the real native chain with known parameters. No
// recording, no sample, nothing third-party.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <vector>

#include "chain_renderer.h"
#include "sonora/analyze/chain_proposal.h"
#include "sonora/analyze/tone_search.h"
#include "sonora/wav_writer.h"
#include "tone_extractor.h"
#include "tone_isolate.h"

namespace sonora::analyze::test {

inline int& failures() {
    static int n = 0;
    return n;
}

inline void check(bool ok, const std::string& what) {
    if (!ok) {
        std::fprintf(stderr, "FAIL: %s\n", what.c_str());
        ++failures();
    }
}

inline bool quick() {
    const char* q = std::getenv("SONORA_DSP_QUICK");
    return q && *q && std::string(q) != "0";
}

// xorshift64*: the same bytes on every compiler, unlike std::uniform_*.
class Rng {
public:
    explicit Rng(std::uint64_t seed) : s_(seed ? seed : 0x9e3779b97f4a7c15ull) {}
    double uniform() {  // [-1, 1)
        s_ ^= s_ >> 12, s_ ^= s_ << 25, s_ ^= s_ >> 27;
        const std::uint64_t r = s_ * 0x2545f4914f6cdd1dull;
        return double(r >> 11) / 4503599627370496.0 - 1.0;
    }

private:
    std::uint64_t s_;
};

struct SynthNote {
    double at_s;
    double f0_hz;
    double peak;  // linear
};

constexpr double kSynthRate = 48000.0;

// One plucked string per note, up to 2.4 s each, summed. `decay_db_per_s`
// sets the loop loss per second whatever the pitch.
inline MonoBuffer synth_guitar(const std::vector<SynthNote>& notes, double seconds, std::uint64_t seed,
                               double decay_db_per_s = 40.0) {
    MonoBuffer out;
    out.sample_rate = kSynthRate;
    out.samples.assign(static_cast<std::size_t>(seconds * kSynthRate), 0.0f);
    Rng rng(seed);
    for (const SynthNote& n : notes) {
        const std::size_t len = static_cast<std::size_t>(std::round(kSynthRate / n.f0_hz));
        const double gain = std::pow(10.0, -decay_db_per_s / (20.0 * n.f0_hz));
        std::vector<double> line(len + 1);
        for (double& v : line) v = rng.uniform();
        // A plucked string's harmonics fall away; white noise would give
        // every harmonic the fundamental's level and leave a waveshaper
        // nothing to add. Two one-pole passes put the corner near 2.5 f0.
        const double a = std::min(0.9, 2.0 * 3.14159265358979 * 2.5 * n.f0_hz / kSynthRate);
        for (int pass = 0; pass < 2; ++pass) {
            double y = line.back();
            for (double& v : line) y += a * (v - y), v = y;
        }
        double mean = 0.0;
        for (double v : line) mean += v;
        mean /= double(line.size());
        for (double& v : line) v -= mean;
        const std::size_t start = static_cast<std::size_t>(n.at_s * kSynthRate);
        const std::size_t count = std::min(out.samples.size() - std::min(start, out.samples.size()),
                                           static_cast<std::size_t>(2.4 * kSynthRate));
        std::vector<double> note(count);
        double peak = 0.0;
        std::size_t idx = 0;
        for (std::size_t i = 0; i < count; ++i) {
            const double y = line[idx];
            const double next = line[(idx + 1) % line.size()];
            note[i] = y;
            line[idx] = gain * 0.5 * (y + next);
            idx = (idx + 1) % line.size();
            peak = std::max(peak, std::fabs(y));
        }
        for (std::size_t i = 0; i < count; ++i) out.samples[start + i] += static_cast<float>(note[i] / peak * n.peak);
    }
    return out;
}

// The seeded DI of the suite: six pitches, each played loud, then the six
// again soft (10 dB apart), `spacing_s` apart, repeating. Pitches and
// dynamics repeat so the level-dependence of the harmonics is not
// confounded with pitch. Single notes: the tracker is monophonic.
inline MonoBuffer synth_di(double seconds, std::uint64_t seed = 7, double spacing_s = 1.6) {
    const double pitch[6] = {82.41, 110.0, 146.83, 196.0, 246.94, 329.63};
    const double loud = 0.5, soft = loud * std::pow(10.0, -10.0 / 20.0);
    std::vector<SynthNote> notes;
    double t = 0.1;
    for (int k = 0; t + 1.6 < seconds; ++k, t += spacing_s)
        notes.push_back({t, pitch[k % 6], (k / 6) % 2 == 0 ? loud : soft});
    return synth_guitar(notes, seconds, seed);
}

// The same note schedule as synth_di() with a pure sine per note (no natural
// harmonics): what a shaper adds is then all there is to read, e.g. the
// odd/even split of a symmetric against a biased curve.
inline MonoBuffer synth_sine_di(double seconds, double spacing_s = 1.3, double decay_db_per_s = 40.0) {
    const double pitch[6] = {82.41, 110.0, 146.83, 196.0, 246.94, 329.63};
    const double loud = 0.5, soft = loud * std::pow(10.0, -10.0 / 20.0);
    MonoBuffer out;
    out.sample_rate = kSynthRate;
    out.samples.assign(static_cast<std::size_t>(seconds * kSynthRate), 0.0f);
    double t = 0.1;
    for (int k = 0; t + 1.6 < seconds; ++k, t += spacing_s) {
        const double f = pitch[k % 6], amp = (k / 6) % 2 == 0 ? loud : soft;
        const std::size_t start = static_cast<std::size_t>(t * kSynthRate);
        for (std::size_t i = 0; i < static_cast<std::size_t>(1.6 * kSynthRate) && start + i < out.samples.size(); ++i) {
            const double s = double(i) / kSynthRate;
            out.samples[start + i] += static_cast<float>(amp * std::exp(-decay_db_per_s / 8.685889638 * s) *
                                                         std::sin(2.0 * 3.14159265358979 * f * s));
        }
    }
    return out;
}

// Kick, snare and a bass line, seeded: the "band" a guitar is mixed into.
inline MonoBuffer synth_band(double seconds, std::uint64_t seed = 11, bool with_bass = true) {
    MonoBuffer b;
    b.sample_rate = kSynthRate;
    b.samples.assign(static_cast<std::size_t>(seconds * kSynthRate), 0.0f);
    Rng rng(seed);
    const double kPi = 3.14159265358979323846;
    for (std::size_t i = 0; i < b.samples.size(); ++i) {
        const double t = double(i) / kSynthRate;
        const double beat = std::fmod(t, 0.5);
        const double kick = std::sin(2.0 * kPi * (50.0 * beat + 100.0 * 0.03 * (1.0 - std::exp(-beat / 0.03)))) * std::exp(-beat / 0.12);
        const bool snare_beat = std::fmod(t, 1.0) >= 0.5;
        const double snare = snare_beat ? rng.uniform() * std::exp(-beat / 0.07) : 0.0;
        const double bass_f = (std::fmod(std::floor(t / 2.0), 2.0) == 0.0) ? 55.0 : 73.4;
        const double bass = !with_bass ? 0.0 : 0.6 * std::sin(2.0 * kPi * bass_f * t) + 0.2 * std::sin(4.0 * kPi * bass_f * t);
        b.samples[i] = static_cast<float>(0.5 * kick + 0.35 * snare + bass);
    }
    return b;
}

inline double rms_of(const std::vector<float>& x) {
    double s = 0.0;
    for (float v : x) s += double(v) * double(v);
    return std::sqrt(s / double(std::max<std::size_t>(x.size(), 1)));
}

// a + b scaled so b sits `db` relative to a's RMS.
inline MonoBuffer mix_at(const MonoBuffer& a, const MonoBuffer& b, double db) {
    MonoBuffer m = a;
    const double g = std::pow(10.0, db / 20.0) * rms_of(a.samples) / std::max(rms_of(b.samples), 1e-12);
    for (std::size_t i = 0; i < m.samples.size() && i < b.samples.size(); ++i)
        m.samples[i] += static_cast<float>(double(b.samples[i]) * g);
    return m;
}

// A chain of the tonematch shape with named parameters.
inline ProposalStep step(const char* plugin, std::vector<ProposalParam> params) {
    ProposalStep s;
    s.plugin_id = plugin;
    s.params = std::move(params);
    return s;
}

inline ChainProposal chain_of(std::vector<ProposalStep> steps) {
    ChainProposal c;
    c.steps = std::move(steps);
    return c;
}

// The DI through a chain, with the real native processors.
inline bool render_through(const ChainProposal& c, const MonoBuffer& di, MonoBuffer& out,
                           tonematch::NativeChainRenderer* r = nullptr) {
    tonematch::NativeChainRenderer own;
    std::string err;
    const bool ok = (r ? *r : own).render(c, di, out, err);
    if (!ok) std::fprintf(stderr, "render failed: %s\n", err.c_str());
    return ok;
}

inline bool features_of(const MonoBuffer& audio, FeatureSet& out, const InstrumentProfile& p = guitar_profile()) {
    tonematch::ToneFeatureExtractor ex;
    std::string err;
    const bool ok = ex.extract(audio, p, out, err);
    if (!ok) std::fprintf(stderr, "extract failed: %s\n", err.c_str());
    return ok;
}

inline double value_of(const FeatureSet& s, const char* family, const char* id, std::size_t i = 0) {
    const FeatureValue* v = s.find(family, id);
    return v && v->valid ? v->values[i] : std::nan("");
}

inline bool write_wav(const std::string& path, const MonoBuffer& b) {
    sonora::WavWriter w;
    if (!w.open(path, static_cast<std::uint32_t>(b.sample_rate), 1, sonora::WavWriter::Format::Float32, 0)) return false;
    const bool ok = w.write(b.samples.data(), b.samples.size());
    w.close();
    return ok;
}

// A scratch directory unique to the test binary, emptied on creation.
inline std::string scratch_dir(const char* name) {
    namespace fs = std::filesystem;
    const fs::path p = fs::temp_directory_path() / (std::string("sonora_tonematch_") + name);
    std::error_code ec;
    fs::remove_all(p, ec);
    fs::create_directories(p, ec);
    return p.string();
}

}  // namespace sonora::analyze::test
