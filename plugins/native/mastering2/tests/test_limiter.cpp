// SPDX-License-Identifier: GPL-3.0-or-later
//
// Stage 13 (ADR-0389 section 8; plan section 7, rows 22 and 23): the ceiling
// is held on the 16x reference however hot, a kick over it moves the voice
// less than AS Limiter does, and at rest it is a delay.
#include <memory>

#include "m2_test.h"
#include "sonora/dsp/reference_peak.h"
#include "sonora/native/limiter.h"
#include "two_band_limiter.h"

using namespace m2_test;
using namespace sonora::native;
namespace tb = sonora::native::mastering2::two_band;
namespace m2 = sonora::native::mastering2;

namespace {

std::unique_ptr<Processor> two_band(double fs, float drive, float ceiling, float low_first,
                                    std::uint32_t max_frames = 128) {
    auto p = m2::make_two_band_limiter();
    p->set_param(tb::kDrive, drive);
    p->set_param(tb::kCeiling, ceiling);
    p->set_param(tb::kLowFirst, low_first);
    CHECK(p->prepare(fs, max_frames, 2));
    return p;
}

void rest() {
    for (const double fs : {44100.0, 48000.0, 88200.0, 96000.0}) {
        auto p = two_band(fs, 0.0f, -1.0f, 3.0f);
        const Chans x = noise(static_cast<std::size_t>(fs), 0.4, 5u);
        const double w = max_diff(render(*p, x), x, p->latency());
        CHECK(w < 1e-5, "%g Hz: %g", fs, w);
    }
}

// A kick every half second and a 1 kHz tone, both channels alike. The kick
// starts over 4 ms: a corner at its onset would itself put energy at 1 kHz.
Chans kick_and_tone(double fs, double seconds, double kick, double tone) {
    const auto n = static_cast<std::size_t>(seconds * fs);
    const auto period = static_cast<std::size_t>(0.5 * fs);
    Chans x = zeros(n);
    for (std::size_t i = 0; i < n; ++i) {
        const double t = static_cast<double>(i % period) / fs;
        const double v = kick * std::exp(-t / 0.08) * (1.0 - std::exp(-t / 0.004)) * std::sin(2.0 * kPi * 60.0 * t) +
                         tone * std::sin(2.0 * kPi * 1000.0 * static_cast<double>(i) / fs);
        x[0][i] = x[1][i] = static_cast<float>(v);
    }
    return x;
}

void ceiling_holds() {
    for (const double fs : {44100.0, 48000.0, 96000.0}) {
        Chans square = zeros(static_cast<std::size_t>(fs));
        for (std::size_t i = 0; i < square[0].size(); ++i) {
            square[0][i] = std::fmod(static_cast<double>(i) * 70.0 / fs, 1.0) < 0.5 ? 0.9f : -0.9f;
            square[1][i] = -0.5f * square[0][i];
        }
        for (const Chans& x : {noise(static_cast<std::size_t>(fs), 0.9, 7u), kick_and_tone(fs, 1.0, 0.8, 0.2), square}) {
            for (const float low_first : {0.0f, 3.0f, 6.0f}) {
                for (const float ceiling : {-0.3f, -6.0f}) {
                    auto p = two_band(fs, 12.0f, ceiling, low_first);
                    // It ends in silence: the reference would read a file cut
                    // off at full level as a peak of its own.
                    Chans in = x;
                    for (auto& c : in) c.resize(c.size() + static_cast<std::size_t>(0.1 * fs), 0.0f);
                    for (const auto& c : render(*p, in)) {
                        const double top = 20.0 * std::log10(sonora::dsp::reference_true_peak(c.data(), c.size(), 0.3));
                        CHECK(top <= ceiling, "%g Hz, lows %g dB: %.3f dBTP over %.1f", fs, double(low_first), top,
                              double(ceiling));
                    }
                }
            }
        }
    }
}

// Peak-to-peak of the 1 kHz tone's level, dB, in 10 ms windows over the last
// second. A Hann window of 10 ms rejects the kick by its own sidelobes.
double modulation_db(const Chans& y, double fs) {
    double lo = 1e30, hi = 0.0;
    const auto win = static_cast<std::size_t>(0.010 * fs);
    for (std::size_t at = y[0].size() - static_cast<std::size_t>(fs); at + win <= y[0].size(); at += win / 2) {
        const double p = tone_power(y[0], fs, 1000.0, at, at + win);
        lo = std::min(lo, p);
        hi = std::max(hi, p);
    }
    return db(hi / lo);
}

void the_voice_stays() {
    const double fs = 48000.0;
    // Peaks about 4 dB over a ceiling of -1 dB.
    const Chans x = kick_and_tone(fs, 6.0, 1.6, 0.10);
    auto alone = make_limiter();
    alone->set_param(limiter::kCeiling, -1.0f);
    alone->set_param(limiter::kRelease, 100.0f);
    alone->set_param(limiter::kLookahead, 5.0f);
    alone->set_param(limiter::kTruePeak, 1.0f);
    CHECK(alone->prepare(fs, 128, 2));
    auto split = two_band(fs, 0.0f, -1.0f, 3.0f);
    const double one = modulation_db(render(*alone, x), fs), two = modulation_db(render(*split, x), fs);
    CHECK(one > 2.0, "the comparison needs AS Limiter to work: %.2f dB", one);
    CHECK(20.0 * std::log10(one / two) >= 6.0, "the tone moves %.2f dB, with AS Limiter %.2f", two, one);
}

void one_output_for_any_block_size() {
    const Chans x = kick_and_tone(48000.0, 2.0, 1.2, 0.3);
    const std::vector<Ev> events = {{20011, tb::kDrive, 9.0f}, {50021, tb::kLowFirst, 6.0f}};
    auto ref = two_band(48000.0, 3.0f, -1.0f, 3.0f);
    const Chans want = render(*ref, x, 128, events);
    for (const std::uint32_t block : {32u, 1024u}) {
        auto p = two_band(48000.0, 3.0f, -1.0f, 3.0f, block);
        CHECK(max_diff(render(*p, x, block, events), want, 0) == 0.0, "blocks of %u differ", block);
    }
}

}  // namespace

int main() {
    rest();
    ceiling_holds();
    the_voice_stays();
    one_output_for_any_block_size();
    return finish("mastering2 limiter");
}
