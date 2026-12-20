// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Clip (quality off) into AS Limiter (look-ahead 3 ms, release 4.5 ms,
// true peak on): the Main bus tail where offline bounces showed one-sample
// gain steps of +0.8 to +1.2 dB on clipped guitar, at instants that moved
// from render to render. Two properties, on clipped programme (a tone with
// noise bursts, driven through the clip so its output sits on the ceiling):
// - the chain's output does not depend on how the audio is split into
//   blocks, nor on parameter changes landing at block boundaries;
// - the limiter's gain (its output over its input, delayed by its reported
//   latency) never moves by more than kMaxStepDb in one sample: its gain is
//   a ramp, so a step is a defect, not character.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <vector>

#include "sonora/measure/measure.h"
#include "sonora/native/clip.h"
#include "sonora/native/limiter.h"

namespace {

using namespace sonora;
using measure::Chans;
using measure::Event;

constexpr double kRate = 48000.0;
constexpr std::size_t kFrames = 96000;  // 2 s
// The look-ahead stage's double moving average moves at most a few tenths
// of a dB per sample on a full-depth change; a step past this is a jump.
constexpr double kMaxStepDb = 0.5;

int failures = 0;

void check(bool ok, const char* what) {
    if (!ok) {
        std::fprintf(stderr, "FAIL: %s\n", what);
        ++failures;
    }
}

// A 196 Hz tone and its octave with bursts of noise, identical on both
// channels (a mono guitar on a stereo bus), hot enough to clip hard.
Chans programme(std::uint32_t seed) {
    Chans x(2, std::vector<float>(kFrames));
    std::uint32_t s = seed;
    for (std::size_t i = 0; i < kFrames; ++i) {
        s ^= s << 13;
        s ^= s >> 17;
        s ^= s << 5;
        const double noise = static_cast<double>(s) / 4294967296.0 * 2.0 - 1.0;
        const double t = static_cast<double>(i) / kRate;
        const bool burst = (i / 4800) % 3 == 1;
        const double env = 0.6 + 0.4 * std::sin(2.0 * 3.141592653589793 * 1.3 * t);
        const double v = env * (1.4 * std::sin(2.0 * 3.141592653589793 * 196.0 * t) +
                                0.5 * std::sin(2.0 * 3.141592653589793 * 392.0 * t + 0.3)) +
                         (burst ? 0.8 * noise : 0.05 * noise);
        x[0][i] = x[1][i] = static_cast<float>(v);
    }
    return x;
}

struct Setting {
    float clip_ceiling;
    float clip_softness;
    float lim_input;
    float lim_ceiling;
};

struct Chain {
    std::unique_ptr<native::Processor> clip = native::make_clip();
    std::unique_ptr<native::Processor> lim = native::make_limiter();
};

Chain make_chain(const Setting& st, std::uint32_t block) {
    Chain c;
    c.clip->set_param(native::clip::kQuality, 3.0f);  // off: no latency
    c.clip->set_param(native::clip::kCeiling, st.clip_ceiling);
    c.clip->set_param(native::clip::kSoftness, st.clip_softness);
    c.lim->set_param(native::limiter::kInput, st.lim_input);
    c.lim->set_param(native::limiter::kCeiling, st.lim_ceiling);
    c.lim->set_param(native::limiter::kRelease, 4.5f);
    c.lim->set_param(native::limiter::kLookahead, 3.0f);
    c.lim->set_param(native::limiter::kTruePeak, 1.0f);
    c.clip->prepare(kRate, block, 2);
    c.lim->prepare(kRate, block, 2);
    return c;
}

// Automation upstream, seen by the clip as moves of its input gain at
// frames that are not block multiples.
std::vector<Event> clip_moves() {
    std::vector<Event> ev;
    for (std::uint64_t f = 7001, k = 0; f < kFrames; f += 9973, ++k) {
        ev.push_back({f, native::clip::kInput, (k % 2) ? 6.0f : 4.5f});
    }
    return ev;
}

struct Run {
    Chans mid;  // the clip's output: the limiter's input
    Chans out;
    std::uint32_t latency = 0;
};

Run render(const Setting& st, std::uint32_t block, const Chans& x, const std::vector<Event>& ev) {
    Chain c = make_chain(st, block);
    measure::RenderOptions o;
    o.block = block;
    Run r;
    r.mid = measure::render(*c.clip, x, ev, o);
    r.out = measure::render(*c.lim, r.mid, {}, o);
    r.latency = c.lim->latency();
    return r;
}

double max_diff(const Chans& a, const Chans& b) {
    double d = 0.0;
    for (std::size_t c = 0; c < a.size(); ++c) {
        for (std::size_t i = 0; i < a[c].size(); ++i) d = std::max(d, std::fabs(double(a[c][i]) - b[c][i]));
    }
    return d;
}

// Largest one-sample change of the limiter's gain in dB, and where.
double worst_step_db(const Run& r, float input_db, std::size_t* at) {
    const double drive = std::pow(10.0, input_db / 20.0);
    double worst = 0.0;
    double prev = 0.0;
    bool have_prev = false;
    const std::size_t from = r.latency + 4800;  // past the start-up
    for (std::size_t i = from; i < kFrames; ++i) {
        const double x = r.mid[0][i - r.latency] * drive;
        if (std::fabs(x) < 0.1) {
            have_prev = false;
            continue;
        }
        const double g = 20.0 * std::log10(std::fabs(r.out[0][i] / x));
        if (have_prev && std::fabs(g - prev) > worst) {
            worst = std::fabs(g - prev);
            *at = i;
        }
        prev = g;
        have_prev = true;
    }
    return worst;
}

}  // namespace

int main() {
    const Setting settings[] = {
        {-1.0f, 40.0f, 0.0f, -1.0f},  // clip output sits on the limiter's ceiling
        {-1.0f, 0.0f, 0.0f, -1.0f},   // hard clip, flat tops at the ceiling
        {-1.0f, 0.0f, 2.0f, -1.0f},   // flat tops 2 dB into the limiter
        {-3.0f, 20.0f, 4.0f, -1.0f},
    };
    const std::uint32_t blocks[] = {32, 64, 100, 128, 256, 512, 1000, 1024, 4096};
    const Chans x = programme(12345u);
    const std::vector<Event> ev = clip_moves();
    for (const Setting& st : settings) {
        const Run ref = render(st, 128, x, ev);
        const Run again = render(st, 128, x, ev);
        const double d_again = max_diff(ref.out, again.out);
        std::printf("clip %.1f/%.0f%% lim in %+.1f ceil %.1f: same blocks twice, max diff %.3g\n",
                    st.clip_ceiling, st.clip_softness, st.lim_input, st.lim_ceiling, d_again);
        check(d_again == 0.0, "the same render twice differs");
        for (std::uint32_t b : blocks) {
            const Run r = render(st, b, x, ev);
            std::size_t at = 0;
            const double step = worst_step_db(r, st.lim_input, &at);
            const double d = max_diff(ref.out, r.out);
            std::printf("  block %4u: latency %u, worst gain step %.3f dB at %zu, max diff vs 128 %.3g\n", b,
                        r.latency, step, at, d);
            check(r.latency == ref.latency, "latency depends on the block size");
            check(step <= kMaxStepDb, "one-sample gain step");
            check(d <= 1e-6, "output depends on the block size");
        }
    }
    std::printf("%s (%d failures)\n", failures == 0 ? "PASS" : "FAIL", failures);
    return failures == 0 ? 0 : 1;
}
