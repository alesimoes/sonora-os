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
#include "sonora/native/format/bridge.h"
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
    float clip_input;
    float clip_ceiling;
    float clip_softness;
    float clip_quality;  // clip::kFactors index: 0 2x, 1 4x, 2 8x, 3 off
    float lim_input;
    float lim_ceiling;
};

struct Chain {
    std::unique_ptr<native::Processor> clip = native::make_clip();
    std::unique_ptr<native::Processor> lim = native::make_limiter();
};

Chain make_chain(const Setting& st, std::uint32_t block) {
    Chain c;
    c.clip->set_param(native::clip::kInput, st.clip_input);
    c.clip->set_param(native::clip::kQuality, st.clip_quality);
    c.clip->set_param(native::clip::kLink, 1.0f);
    c.clip->set_param(native::clip::kCeiling, st.clip_ceiling);
    c.clip->set_param(native::clip::kSoftness, st.clip_softness);
    c.lim->set_param(native::limiter::kInput, st.lim_input);
    c.lim->set_param(native::limiter::kCeiling, st.lim_ceiling);
    c.lim->set_param(native::limiter::kRelease, 4.5008f);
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
        ev.push_back({f, native::clip::kInput, (k % 2) ? 2.0f : 0.8f});
    }
    return ev;
}

struct Run {
    Chans mid;  // the clip's output: the limiter's input
    Chans out;
    std::uint32_t latency = 0;
    std::uint32_t chain_latency = 0;
};

Run render(const Setting& st, std::uint32_t block, const Chans& x, const std::vector<Event>& ev) {
    Chain c = make_chain(st, block);
    measure::RenderOptions o;
    o.block = block;
    Run r;
    r.chain_latency = c.clip->latency() + c.lim->latency();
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

// The saved Main bus chain loaded the way the bounce's host loads it
// (engine/control/src/render_hosting.cpp asks for kLoadReactivate): the
// instance is activated at its defaults, the session's values arrive in the
// first block, then it is re-activated. Without that last step the look-ahead
// would wait and the limiter would run instant, whose gain drops in one
// sample by design (limiter_instant.h).
void loaded_like_the_bounce() {
    using native::format::Bridge;
    Bridge b(native::make_limiter(), 2);
    b.activate(kRate, 512);
    b.set_value(native::limiter::kInput, 7.5f);
    b.set_value(native::limiter::kCeiling, -0.998785f);
    b.set_value(native::limiter::kRelease, 4.5008f);
    b.set_value(native::limiter::kLookahead, 3.0f);
    b.set_value(native::limiter::kTruePeak, 1.0f);
    std::vector<float> l(512, 0.0f), r(512, 0.0f);
    float* io[2] = {l.data(), r.data()};
    const float* in[2] = {io[0], io[1]};
    b.run(in, io, 512, native::Transport{});
    const std::uint32_t before = b.latency();
    b.activate(kRate, 512);
    std::printf("bridge load: latency %u after the first block, %u after re-activation\n", before, b.latency());
    check(before == 0, "a look-ahead set while running waits for activate (bridge.h)");
    check(b.latency() > 144, "re-activated limiter is not the look-ahead one");
}

}  // namespace

int main() {
    // The saved session: clip {input 0.8, ceiling -10.2, softness 70, link},
    // limiter {input 7.5, ceiling -0.998785, release 4.5008, look-ahead 3,
    // true peak}; the clip's quality as saved (3 = off) and every other mode.
    std::vector<Setting> settings;
    for (float q : {3.0f, 2.0f, 1.0f, 0.0f}) settings.push_back({0.8f, -10.2f, 70.0f, q, 7.5f, -0.998785f});
    settings.push_back({0.8f, -1.0f, 0.0f, 3.0f, 0.0f, -1.0f});  // flat tops on the limiter's ceiling
    settings.push_back({0.8f, -3.0f, 20.0f, 3.0f, 4.0f, -1.0f});
    const std::uint32_t blocks[] = {32, 64, 100, 128, 256, 512, 1000, 1024, 4096};
    const Chans x = programme(12345u);
    const std::vector<Event> ev = clip_moves();
    for (const Setting& st : settings) {
        const Run ref = render(st, 128, x, ev);
        const Run again = render(st, 128, x, ev);
        const double d_again = max_diff(ref.out, again.out);
        std::printf("clip in %.1f ceil %.1f soft %.0f%% q %.0f / lim in %+.1f ceil %.4f: twice, max diff %.3g\n",
                    st.clip_input, st.clip_ceiling, st.clip_softness, st.clip_quality, st.lim_input,
                    st.lim_ceiling, d_again);
        check(d_again == 0.0, "the same render twice differs");
        for (std::uint32_t b : blocks) {
            const Run r = render(st, b, x, ev);
            std::size_t at = 0;
            const double step = worst_step_db(r, st.lim_input, &at);
            const double d = max_diff(ref.out, r.out);
            std::printf("  block %4u: chain latency %u, worst gain step %.3f dB at %zu, max diff vs 128 %.3g\n", b,
                        r.chain_latency, step, at, d);
            check(r.chain_latency == ref.chain_latency, "latency depends on the block size");
            check(step <= kMaxStepDb, "one-sample gain step");
            // The oversampled clip's servo trim steps once per block by
            // design (clip.cpp servo_trim), so only "off" is held to it.
            if (st.clip_quality == 3.0f) check(d <= 1e-6, "output depends on the block size");
        }
    }
    loaded_like_the_bounce();
    std::printf("%s (%d failures)\n", failures == 0 ? "PASS" : "FAIL", failures);
    return failures == 0 ? 0 : 1;
}
