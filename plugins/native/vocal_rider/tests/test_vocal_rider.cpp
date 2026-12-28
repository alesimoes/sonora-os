// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Vocal Rider's behaviour (ADR-0416). Tones at 997 Hz: the rider reads them
// 3.01 dB under their peak (rider_law.h), so every expected gain is
// arithmetic, not a model's figure.
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "rider_law.h"
#include "sonora/measure/measure.h"
#include "sonora/native/vocal_rider.h"

namespace {

using sonora::measure::Chans;
using sonora::measure::Config;
namespace measure = sonora::measure;

constexpr double kFs = 48000.0;
int failed = 0;

void expect(bool ok, const std::string& what, double got) {
    if (ok) return;
    ++failed;
    std::fprintf(stderr, "FAIL %s: %.4f\n", what.c_str(), got);
}

Chans tone(double peak_db, double seconds) { return measure::sine(kFs, 997.0, peak_db, seconds); }

Chans run(const Config& c, const Chans& x, std::uint32_t block = 128) {
    auto p = sonora::native::make_vocal_rider();
    measure::apply(*p, c);
    p->prepare(kFs, block, static_cast<std::uint32_t>(x.size()));
    expect(p->latency() == 0, "latency is zero", p->latency());
    measure::RenderOptions opt;
    opt.block = block;
    return measure::render(*p, x, {}, opt);
}

// Gain over the 50 ms that end at `seconds`.
double gain_db(const Chans& y, const Chans& x, double seconds) {
    const auto to = static_cast<std::size_t>(seconds * kFs);
    const auto from = to - static_cast<std::size_t>(0.05 * kFs);
    return measure::to_db(measure::rms(y[0], from, to)) - measure::to_db(measure::rms(x[0], from, to));
}

void rides_to_target() {
    const Config c = {{"target", -23.0f}, {"range_min", -12.0f}, {"range_max", 12.0f}};
    for (const float attack : {0.0f, 1.0f}) {
        Config a = c;
        a.push_back({"attack", attack});
        for (const double peak : {-26.0, -14.0}) {
            const Chans x = tone(peak, 6.0);
            const double g = gain_db(run(a, x), x, 6.0);
            const double want = -23.0 - (peak - 3.01);
            expect(std::fabs(g - want) < 0.2, "settles on target from " + std::to_string(peak), g);
        }
    }
}

void stays_in_range() {
    const Config c = {{"target", -12.0f}, {"range_min", -2.0f}, {"range_max", 3.0f}};
    const Chans quiet = tone(-35.0, 5.0);
    expect(std::fabs(gain_db(run(c, quiet), quiet, 5.0) - 3.0) < 0.05, "up stops at range", gain_db(run(c, quiet), quiet, 5.0));
    const Chans loud = tone(-1.0, 5.0);
    expect(std::fabs(gain_db(run(c, loud), loud, 5.0) + 2.0) < 0.05, "down stops at range", gain_db(run(c, loud), loud, 5.0));
}

// Under Idle from the start, nothing is touched at all.
void leaves_silence_alone() {
    const Chans x = tone(-55.0, 2.0);
    const Chans y = run({{"target", -18.0f}, {"range_max", 12.0f}, {"idle_level", -45.0f}}, x);
    double worst = 0.0;
    for (std::size_t i = 0; i < x[0].size(); ++i) worst = std::fmax(worst, std::fabs(y[0][i] - x[0][i]));
    expect(worst < 1e-6, "below idle the output is the input", worst);
}

// A quiet phrase is raised; the breath after it is not, and the next phrase
// does not start louder than the range allows.
void does_not_push_breaths() {
    const Config c = {{"target", -18.0f}, {"range_max", 9.0f}, {"idle_level", -45.0f}};
    const Chans x = measure::concat({tone(-24.0, 3.0), tone(-55.0, 4.0), tone(-24.0, 2.0)});
    const Chans y = run(c, x);
    expect(gain_db(y, x, 3.0) > 8.0, "the phrase is raised", gain_db(y, x, 3.0));
    expect(std::fabs(gain_db(y, x, 7.0)) < 0.2, "the breath is at unity", gain_db(y, x, 7.0));
    expect(gain_db(y, x, 9.0) <= 9.05, "the next phrase is inside the range", gain_db(y, x, 9.0));
}

// Target and both ranges at the ends of their knobs: the voice comes out at
// Target, and the fader travels as far as the range says.
void target_and_ranges_give_their_number() {
    for (const float target : {-36.0f, -6.0f}) {
        const Config c = {{"target", target}, {"range_min", -12.0f}, {"range_max", 12.0f}};
        for (const double off : {-6.0, 6.0}) {
            const Chans x = tone(target + off + 3.01, 6.0);
            const double g = gain_db(run(c, x), x, 6.0);
            expect(std::fabs(g + off) < 0.2, "on target " + std::to_string(target), g);
        }
    }
    const Chans quiet = tone(-35.0, 6.0), loud = tone(-1.0, 6.0);
    const Config wide = {{"target", -18.0f}, {"range_min", -12.0f}, {"range_max", 12.0f}};
    const double up = gain_db(run(wide, quiet), quiet, 6.0), down = gain_db(run(wide, loud), loud, 6.0);
    expect(std::fabs(up - 12.0) < 0.05, "Range up 12 dB", up);
    expect(std::fabs(down + 12.0) < 0.05, "Range down 12 dB", down);
}

// Idle level is the reading under which there is no voice.
void idle_level_is_the_threshold() {
    for (const float idle : {-60.0f, -30.0f}) {
        const Config c = {{"target", -18.0f}, {"range_min", -12.0f}, {"range_max", 6.0f}, {"idle_level", idle}};
        const Chans over = tone(idle + 1.0 + 3.01, 4.0), under = tone(idle - 1.0 + 3.01, 4.0);
        const double g = gain_db(run(c, over), over, 4.0), h = gain_db(run(c, under), under, 4.0);
        expect(g > 5.9, "1 dB over idle it rides", g);
        expect(std::fabs(h) < 1e-3, "1 dB under it does not", h);
    }
}

// Output is after the fader, in dB.
void output_adds_its_number() {
    const Chans x = tone(-55.0, 1.0);  // idle: the fader is at 0
    for (const float db : {-12.0f, 12.0f}) {
        const double g = gain_db(run({{"output", db}}, x), x, 1.0);
        expect(std::fabs(g - db) < 0.01, "output " + std::to_string(db), g);
    }
}

// The three times the Attack tooltip names, on the law itself: the reading
// covers 63 % of a step in the first, and the fader goes back to 0 dB in the
// other two (down from a boost, up from a cut).
void attack_times_are_the_tooltips() {
    using namespace sonora::native::vocal_rider;
    struct Want {
        bool fast;
        double level, down, up;
    };
    for (const Want w : {Want{false, 0.300, 0.200, 0.800}, Want{true, 0.100, 0.030, 0.150}}) {
        RiderLaw law;
        law.prepare(kFs);
        law.set_fast(w.fast);
        law.reset();
        const auto feed = [&](double power, double seconds) {
            for (long i = 0, n = std::lround(seconds * kFs); i < n; ++i) law.tick(power, -30.0, -12.0, 12.0, -45.0);
        };
        feed(power_of(-30.0), 1.0);
        feed(power_of(-20.0), w.level);
        const double read = level_db(power_of(-20.0) + (power_of(-30.0) - power_of(-20.0)) * std::exp(-1.0));
        expect(std::fabs(law.level() - read) < 1e-3, "level time", law.level() - read);
        for (const double voice : {-20.0, -40.0}) {
            feed(power_of(voice), 6.0);
            for (long i = 0; law.active() && i < 48000; ++i) law.tick(0.0, -30.0, -12.0, 12.0, -45.0);
            const double from = law.ride_db();
            feed(0.0, voice > -30.0 ? w.up : w.down);
            const double share = law.ride_db() / from;
            expect(std::fabs(from) > 5.0 && std::fabs(share - std::exp(-1.0)) < 1e-3, "fader time", share);
        }
    }
}

void bypass_is_the_input() {
    const Chans x = tone(-8.0, 1.0);
    const Chans y = run({{"bypass", 1.0f}, {"target", -30.0f}, {"output", 12.0f}}, x);
    expect(y == x, "bypass is the input", 0.0);
}

void fast_is_faster() {
    const Chans x = measure::concat({tone(-21.0, 3.0), tone(-9.0, 1.0)});
    Config c = {{"target", -24.0f}, {"range_min", -12.0f}, {"range_max", 12.0f}};
    double after[2];
    for (int a = 0; a < 2; ++a) {
        Config one = c;
        one.push_back({"attack", static_cast<float>(a)});
        after[a] = gain_db(run(one, x), x, 3.2);
    }
    expect(after[1] < after[0] - 2.0, "fast has turned down further after 200 ms", after[0] - after[1]);
}

// One gain for both channels: the image does not move.
void links_the_channels() {
    Chans x = tone(-14.0, 3.0);
    for (float& v : x[1]) v *= 0.25f;
    const Chans y = run({{"target", -30.0f}, {"range_min", -12.0f}}, x);
    double worst = 0.0;
    for (std::size_t i = 0; i < x[0].size(); ++i) worst = std::fmax(worst, std::fabs(y[1][i] - 0.25 * y[0][i]));
    expect(worst < 1e-6, "both channels take the same gain", worst);
}

void does_not_depend_on_blocks() {
    const Chans x = measure::concat({tone(-20.0, 0.5), tone(-60.0, 0.3), tone(-8.0, 0.5)});
    const Chans a = run({{"attack", 1.0f}}, x, 32), b = run({{"attack", 1.0f}}, x, 1024);
    double worst = 0.0;
    for (std::size_t i = 0; i < x[0].size(); ++i) worst = std::fmax(worst, std::fabs(a[0][i] - b[0][i]));
    expect(worst < 1e-6, "block size does not change the sound", worst);
}

}  // namespace

int main() {
    rides_to_target();
    stays_in_range();
    leaves_silence_alone();
    does_not_push_breaths();
    fast_is_faster();
    target_and_ranges_give_their_number();
    idle_level_is_the_threshold();
    output_adds_its_number();
    attack_times_are_the_tooltips();
    bypass_is_the_input();
    links_the_channels();
    does_not_depend_on_blocks();
    if (failed != 0) {
        std::fprintf(stderr, "%d check(s) failed\n", failed);
        return 1;
    }
    std::puts("dsp vocal rider ok");
    return 0;
}
