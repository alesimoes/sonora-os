// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Bass Mono v2 (ADR-0388): Clean on the dial is -6 dB at the dial and
// never turns the side over, against a table the editor's curve is held to as
// well (ui/qt/tests/test_bass_mono_curve.cpp); the copy at 100 % / 100 % is
// entered and left without a click; Listen Removed is input minus output; the
// low-end meters read a known signal; an old state and the port defaults are
// the old sound.
#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

#include "sonora/native/bass_mono.h"
#include "sonora/native/processor_base.h"
#include "sonora/native/side_crossover.h"
#include "sonora/native/state.h"

namespace {

using namespace sonora::native;
namespace bm = sonora::native::bass_mono;
using Cx = std::complex<double>;

constexpr double kPi = 3.14159265358979323846;
constexpr double kFs = 48000.0;
int g_failed = 0;

#define CHECK(cond, ...)                                                         \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s  ", __FILE__, __LINE__, #cond); \
            std::fprintf(stderr, " " __VA_ARGS__);                               \
            std::fprintf(stderr, "\n");                                          \
            ++g_failed;                                                          \
        }                                                                        \
    } while (0)

struct Stereo {
    std::vector<float> l, r;
};
struct Ev {
    std::size_t frame;
    std::uint32_t index;
    float value;
};

Stereo render(Processor& p, const Stereo& in, const std::vector<Ev>& events = {}) {
    Stereo out{std::vector<float>(in.l.size()), std::vector<float>(in.l.size())};
    for (std::size_t pos = 0; pos < in.l.size(); pos += 100) {
        const auto n = static_cast<std::uint32_t>(std::min<std::size_t>(100, in.l.size() - pos));
        std::vector<ParamEvent> pe;
        for (const Ev& e : events)
            if (e.frame >= pos && e.frame < pos + n) pe.push_back({static_cast<std::uint32_t>(e.frame - pos), e.index, e.value});
        const float* i[2] = {in.l.data() + pos, in.r.data() + pos};
        float* o[2] = {out.l.data() + pos, out.r.data() + pos};
        p.process(AudioBuffers{i, o, nullptr, 2, 0, n}, pe.data(), static_cast<std::uint32_t>(pe.size()), Transport{});
    }
    return out;
}

std::unique_ptr<Processor> make(const std::vector<std::pair<std::uint32_t, float>>& s) {
    auto p = make_bass_mono();
    for (const auto& x : s) p->set_param(x.first, x.second);
    CHECK(p->prepare(kFs, 512, 2));
    return p;
}

Stereo tone(double hz, double left, double right, double seconds) {
    const auto n = static_cast<std::size_t>(seconds * kFs);
    Stereo s{std::vector<float>(n), std::vector<float>(n)};
    for (std::size_t i = 0; i < n; ++i) {
        const double x = std::sin(2.0 * kPi * hz * static_cast<double>(i) / kFs);
        s.l[i] = static_cast<float>(left * x);
        s.r[i] = static_cast<float>(right * x);
    }
    return s;
}

double rms(const std::vector<float>& x, std::size_t from) {
    double acc = 0.0;
    for (std::size_t i = from; i < x.size(); ++i) acc += static_cast<double>(x[i]) * x[i];
    return std::sqrt(acc / static_cast<double>(x.size() - from));
}

double db(double x) { return 20.0 * std::log10(x); }

// S'/S of the crossover alone, over whole cycles after it has settled.
Cx side_gain(std::uint32_t slope, double dial, double fs, double hz, double wl, double wh) {
    bm::SideCrossover x;
    x.set_slope(slope);
    x.set_freq(dial, fs);
    x.reset();
    const auto settle = static_cast<std::size_t>(fs * 0.5);
    const double cycles = std::max(10.0, std::floor(hz * 0.5));
    const auto n = static_cast<std::size_t>(std::llround(cycles * fs / hz));
    const double w = 2.0 * kPi * hz / fs;
    Cx num(0.0, 0.0), den(0.0, 0.0);
    for (std::size_t i = 0; i < settle + n; ++i) {
        const double in = std::sin(w * static_cast<double>(i));
        double lo = 0.0, hi = 0.0;
        x.tick(in, lo, hi);
        if (i < settle) continue;
        const Cx e = std::polar(1.0, -w * static_cast<double>(i));
        num += (wl * lo + wh * hi) * e;
        den += in * e;
    }
    return num / den;
}

// Side gain (%) and lead (degrees) of Clean on the dial at multiples of the
// dial; the same numbers are in the editor's test.
struct Point {
    double wl, wh, ratio, percent, degrees;
};
constexpr Point kTable[] = {
    {0.0, 1.0, 0.25, 13.2126, 84.3109}, {0.0, 1.0, 1.0, 50.0, 67.8421},      {0.0, 1.0, 2.0, 85.6651, 48.9614},
    {0.0, 1.0, 8.0, 112.4436, 7.1588},  {0.25, 1.5, 0.5, 44.854, 45.5545},   {0.25, 1.5, 3.8, 162.7657, 22.3899},
};

void test_clean_dial_table() {
    for (const Point& p : kTable) {
        const Cx g = side_gain(bm::kCrossoverCleanDial, 90.0, kFs, 90.0 * p.ratio, p.wl, p.wh);
        const double deg = std::arg(g) * 180.0 / kPi;
        CHECK(std::fabs(db(std::abs(g) * 100.0 / p.percent)) <= 0.1 && std::fabs(deg - p.degrees) <= 1.0,
              "%g x the dial: %.3f %% at %.2f deg, want %.3f at %.2f", p.ratio, std::abs(g) * 100.0, deg, p.percent, p.degrees);
    }
}

void test_clean_dial_minus_six() {
    for (double fs : {44100.0, 48000.0, 96000.0})
        for (double dial : {20.0, 90.0, 500.0}) {
            const double got = db(std::abs(side_gain(bm::kCrossoverCleanDial, dial, fs, dial, 0.0, 1.0)));
            std::printf("  Clean on the dial, %.0f Hz at %.0f: %.3f dB\n", dial, fs, got);
            CHECK(std::fabs(got + 6.02) <= 0.2, "dial %g at %g Hz: %.3f dB", dial, fs, got);
        }
}

// A hard-left tone at the dial ends nearer the centre and still on the left.
// 12 dB/oct (what an old session has) puts it on the right: the inversion a
// new insert no longer starts with.
void test_no_side_inversion() {
    const auto lean = [](float slope, float law, double hz) {
        auto p = make({{bm::kSlope, slope}, {bm::kCleanLaw, law}});
        const Stereo y = render(*p, tone(hz, 0.5, 0.0, 1.5));
        return db(rms(y.l, 24000) / rms(y.r, 24000));
    };
    for (double hz : {30.0, 45.0, 60.0, 90.0, 180.0}) {
        const double clean = lean(4.0f, 1.0f, hz), old = lean(1.0f, 0.0f, hz);
        std::printf("  hard left at %.0f Hz: left over right %+.2f dB (12 dB/oct %+.2f)\n", hz, clean, old);
        CHECK(clean > 0.0, "%g Hz: louder on the wrong side (%.2f dB)", hz, clean);
    }
    CHECK(lean(1.0f, 0.0f, 90.0) < -6.0, "12 dB/oct still inverts: the test would prove nothing");
}

// The third difference of a 100 Hz tone at this level is ~1e-6; -60 dBFS is 1e-3.
double worst_step(const Stereo& y) {
    double worst = 0.0;
    for (const auto* ch : {&y.l, &y.r})
        for (std::size_t i = 3; i < ch->size(); ++i)
            worst = std::max(worst, std::fabs(static_cast<double>((*ch)[i]) - 3.0 * (*ch)[i - 1] + 3.0 * (*ch)[i - 2] - (*ch)[i - 3]));
    return worst;
}

// At the corner the 12 dB/oct sum is minus the side, so switching to the copy
// was the largest step there is.
void test_copy_fade() {
    const Stereo in = tone(90.0, 0.25, -0.25, 2.0);
    for (float slope : {1.0f, 2.0f, 3.0f, 4.0f}) {
        auto p = make({{bm::kSlope, slope}});
        const Stereo y = render(*p, in, {{20011, bm::kWidthLow, 100.0f}, {50023, bm::kWidthLow, 0.0f}, {70001, bm::kWidthLow, 100.0f}});
        CHECK(worst_step(y) <= 1e-3, "slope %g: step %g", static_cast<double>(slope), worst_step(y));
        bool same = true;
        for (std::size_t i = 74000; i < in.l.size(); ++i) same = same && y.l[i] == in.l[i] && y.r[i] == in.r[i];
        CHECK(same, "slope %g: settled at 100 / 100 the copy is bit-exact", static_cast<double>(slope));
    }
}

void test_listen_removed() {
    const Stereo in = tone(60.0, 0.4, 0.1, 1.5);
    auto wet = make({{bm::kSlope, 3.0f}});
    auto gone = make({{bm::kSlope, 3.0f}, {bm::kMonitor, 1.0f}});
    const Stereo y = render(*wet, in), z = render(*gone, in);
    double worst = 0.0;
    for (std::size_t i = 0; i < in.l.size(); ++i) {
        worst = std::max(worst, std::fabs(static_cast<double>(in.l[i]) - y.l[i] - z.l[i]));
        worst = std::max(worst, std::fabs(static_cast<double>(in.r[i]) - y.r[i] - z.r[i]));
    }
    CHECK(worst <= 1e-6, "input = output + removed: %g", worst);
    auto p = make({});
    const double step = worst_step(render(*p, in, {{20011, bm::kMonitor, 1.0f}, {40013, bm::kMonitor, 0.0f}}));
    CHECK(step <= 1e-3, "switched while playing: step %g", step);
}

void test_meters() {
    auto p = make({{bm::kSlope, 3.0f}});
    auto& tel = dynamic_cast<ProcessorBase&>(*p).telemetry();
    static sonora::plugin::TelemetrySnapshot s;
    render(*p, tone(30.0, 0.0, 0.0, 0.1));
    CHECK(tel.block().read(s));
    CHECK(s.meters[bm::kMeterCorrIn] == bm::kNoReading && s.meters[bm::kMeterSideOut] == bm::kNoReading, "silence: no reading");
    // The left twice the right at 30 Hz: nearly all of the side is removed.
    render(*p, tone(30.0, 0.5, 0.5 * 0.5, 4.0));
    CHECK(tel.block().read(s));
    CHECK(s.meters[bm::kMeterCorrIn] > 0.99f, "one tone, both sides: %f", static_cast<double>(s.meters[bm::kMeterCorrIn]));
    const double removed = s.meters[bm::kMeterSideIn] - s.meters[bm::kMeterSideOut];
    CHECK(removed > 30.0, "24 dB/oct at a third of the dial removes over 30 dB: %.1f", removed);
    CHECK(tel.block().rejected.load() == 0, "no value rejected");
}

// What the installed build saved, and what a session that moved nothing has.
void test_old_sessions() {
    auto fresh = make_bass_mono();
    CHECK(fresh->param(bm::kSlope) == 1.0f && fresh->param(bm::kCleanLaw) == 0.0f && fresh->param(bm::kMonitor) == 0.0f,
          "the port defaults are the old build's");
    auto p = make_bass_mono();
    std::string why;
    CHECK(load_state(*p,
                     "{\"processor\": \"org.sonora.bass_mono\", \"state_version\": 1, \"params\": {\"bypass\": 0, "
                     "\"freq\": 90, \"slope\": 4, \"width_low\": 0, \"width_high\": 100}}",
                     why),
          "%s", why.c_str());
    CHECK(p->param(bm::kSlope) == 4.0f && p->param(bm::kCleanLaw) == 0.0f, "Clean stays the old Clean");
    CHECK(p->prepare(kFs, 512, 2));
    // Old Clean at its dial: the side is up by 1 dB, not down by 6.
    const Stereo in = tone(90.0, 0.25, -0.25, 1.5);
    const Stereo y = render(*p, in);
    const double got = db(rms(y.l, 24000) / rms(in.l, 24000));
    CHECK(std::fabs(got - 0.97) <= 0.05, "old Clean at the dial: %.3f dB", got);
}

}  // namespace

int main() {
    test_clean_dial_table();
    test_clean_dial_minus_six();
    test_no_side_inversion();
    test_copy_fade();
    test_listen_removed();
    test_meters();
    test_old_sessions();
    if (g_failed != 0) {
        std::fprintf(stderr, "%d check(s) failed\n", g_failed);
        return 1;
    }
    std::printf("dsp_bass_mono_v2: all checks passed\n");
    return 0;
}
