// SPDX-License-Identifier: GPL-3.0-or-later
//
// ADR-0272, slice D: the analytic response each of these processors hands
// its editor must be what the processor does. For each, the real processor is
// rendered through the measurement harness and compared with its model:
//   - multiband (Frequency): the magnitude of the impulse response, every band
//     below its threshold, against frequency() for the whole response and for
//     one band, in minimum-phase and linear-phase mode, within 0.5 dB;
//   - saturator (Harmonics): the peak out for the peak in, and harmonics 2 to 8
//     of a -12 dBFS sine, against transfer() and harmonics(), within 0.5 dB
//     (1 dB at the flat top of the hard curve from 18 dB of drive: the
//     oversampler's Gibbs ripple);
//   - tremolo, chorus, phaser (Shape): the LFO the processor runs, recovered
//     from the gain (tremolo) or the delay of a ramp (chorus, flanger), against
//     shape(), within 0.02 of full scale;
//   - delay (Decay): the peak of each echo of a short burst against decay(),
//     within 0.5 dB, plain and ping-pong, and with tempo sync on the host's
//     tempo (ParamSnapshot::host_tempo_bpm) against the transport the
//     processor was rendered with.
// The report prints a point only when it fails, or with --verbose.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "sonora/measure/measure.h"
#include "sonora/native/chorus.h"
#include "sonora/native/delay.h"
#include "sonora/native/multiband.h"
#include "sonora/native/phaser.h"
#include "sonora/native/response_curves.h"
#include "sonora/native/saturator.h"
#include "sonora/native/tremolo.h"

using namespace sonora;
using namespace sonora::native;
using namespace sonora::measure;

namespace {

constexpr double kToleranceDb = 0.5;
constexpr double kShapeTolerance = 0.02;
constexpr double kPi = 3.14159265358979323846;
int failures = 0;
bool verbose = false;

struct Setting {
    const char* id;
    float value;
};
using Make = std::function<std::unique_ptr<Processor>()>;

std::unique_ptr<Processor> make(const Make& f, const std::vector<Setting>& settings, double fs) {
    auto p = f();
    for (const Setting& s : settings) set(*p, s.id, s.value);
    if (!p->prepare(fs, 128, 2)) {
        std::fprintf(stderr, "prepare failed\n");
        std::exit(2);
    }
    return p;
}

std::vector<float> values_of(const Processor& p) {
    std::vector<float> v(p.descriptor().param_count);
    for (std::uint32_t i = 0; i < v.size(); ++i) v[i] = p.param(i);
    return v;
}

void check(const char* what, double at, double model, double measured, double tol) {
    const double d = std::fabs(model - measured);
    const bool bad = !(d <= tol);
    if (bad) ++failures;
    if (bad || verbose)
        std::printf("%s %-36s at %9.3f: model %9.3f measured %9.3f diff %6.3f\n", bad ? "FAIL" : "  ok", what, at,
                    model, measured, d);
}

// ---- multiband -----------------------------------------------------------------

void multiband_case(const char* name, const std::vector<Setting>& settings, double fs, int band) {
    // Ratio 1 everywhere: no reduction, so the impulse sees the bands as the
    // model draws them.
    std::vector<Setting> all = {{"b1_ratio", 1}, {"b2_ratio", 1}, {"b3_ratio", 1}, {"b4_ratio", 1}};
    all.insert(all.end(), settings.begin(), settings.end());
    auto p = make(make_multiband, all, fs);
    const auto len = static_cast<std::size_t>(1.5 * fs);
    Chans in(2, std::vector<float>(len, 0.0f));
    in[0][0] = in[1][0] = 1.0f;
    const Chans out = render(*p, in);
    static const float kHz[] = {20, 40, 80, 150, 300, 600, 1000, 2000, 4000, 5000, 8000, 12000, 16000, 20000};
    constexpr int kN = sizeof kHz / sizeof kHz[0];
    float db[kN];
    const std::vector<float> v = values_of(*p);
    p->response()->frequency(ParamSnapshot{v.data(), static_cast<std::uint32_t>(v.size())}, fs, kHz, db, kN, band);
    for (int i = 0; i < kN; ++i) {
        if (band >= 0 && std::fabs(db[i]) > 100.0f) continue;  // a band far outside its pass: -120 floor
        const double measured = response_db_deg(out[0], kHz[i], fs).first;
        // Far below the stopband the measurement is a rounding residue.
        if (db[i] < -75.0f && measured < -75.0) continue;
        check(name, kHz[i], db[i], measured, kToleranceDb);
    }
}

void multiband_cases() {
    multiband_case("multiband 4 bands min-phase", {}, 48000.0, -1);
    multiband_case("multiband 3 bands makeup 44.1k",
                   {{"bands", 0}, {"x1", 200}, {"x2", 2500}, {"b1_makeup", 4}, {"b2_makeup", -3}, {"b3_makeup", 6}},
                   44100.0, -1);
    // Auto make-up gives back what a band reduced: here nothing, so a flat line.
    multiband_case("multiband auto make-up", {{"auto_makeup", 1}, {"b1_threshold", -30}, {"b1_ratio", 4}, {"b3_makeup", 2}}, 48000.0, -1);
    multiband_case("multiband solo band 2", {{"b2_solo", 1}, {"b3_makeup", 5}}, 48000.0, -1);
    multiband_case("multiband band 3 curve", {{"b3_makeup", 2}, {"b3_solo", 1}}, 48000.0, 2);
    multiband_case("multiband linear-phase 4 bands", {{"phase", 1}, {"b1_makeup", -4}, {"b4_makeup", 3}}, 48000.0, -1);
    multiband_case("multiband linear-phase band 2", {{"phase", 1}, {"b2_makeup", 3}, {"b2_solo", 1}}, 48000.0, 1);
}

// ---- saturator -----------------------------------------------------------------

// The peak-to-peak half of a steady tone, from its last 20 cycles.
double half_span(const std::vector<float>& x, std::size_t from) {
    float lo = 0.0f, hi = 0.0f;
    for (std::size_t i = from; i < x.size(); ++i) {
        lo = std::min(lo, x[i]);
        hi = std::max(hi, x[i]);
    }
    return 0.5 * (double(hi) - double(lo));
}

double amplitude_at(const std::vector<float>& x, std::size_t from, std::size_t count, double hz, double fs) {
    double re = 0.0, im = 0.0;
    for (std::size_t i = 0; i < count; ++i) {
        const double t = 2.0 * kPi * hz * double(from + i) / fs;
        re += x[from + i] * std::cos(t);
        im += x[from + i] * std::sin(t);
    }
    return 2.0 * std::sqrt(re * re + im * im) / double(count);
}

// The one place the flat top overshoots enough to need more than the 0.5 dB:
// the hard curve driven well past its knee (measured 0.9 dB at 24 dB drive).
bool hard_and_driven(const std::vector<Setting>& settings) {
    float shape = 0.0f, drive = 12.0f;
    for (const Setting& s : settings) {
        if (std::strcmp(s.id, "shape") == 0) shape = s.value;
        if (std::strcmp(s.id, "drive") == 0) drive = s.value;
    }
    return shape == 2.0f && drive >= 18.0f;
}

void saturator_case(const char* name, const std::vector<Setting>& settings) {
    constexpr double fs = 48000.0;
    const bool flat_top_allowed = hard_and_driven(settings);
    // 750 Hz: 64 samples a cycle, so 40 cycles are a whole number of samples
    // and the DFT bins fall on the harmonics.
    constexpr double f0 = 750.0;
    std::vector<Setting> all = {{"quality", 2}, {"tone", 0}};
    all.insert(all.end(), settings.begin(), settings.end());
    auto p = make(make_saturator, all, fs);
    const std::vector<float> v = values_of(*p);
    const ParamSnapshot snap{v.data(), static_cast<std::uint32_t>(v.size())};
    const ResponseModel* model = p->response();

    // Transfer: steady peaks at six levels.
    for (double level : {-48.0, -36.0, -24.0, -12.0, -6.0, 0.0}) {
        auto q = make(make_saturator, all, fs);
        const Chans out = render(*q, sine(fs, f0, level, 0.5));
        const double measured = 20.0 * std::log10(half_span(out[0], 12000));
        const float in_db = static_cast<float>(level);
        float model_db = 0.0f;
        model->transfer(snap, &in_db, &model_db, 1);
        // A flat-topped output (the hard curve driven well past its knee) is
        // band-limited by the oversampler's filter, which overshoots the flat
        // top by the Gibbs ripple (0.9 dB measured at 24 dB drive, 0 dBFS in);
        // the graph shows the curve, not the ripple, so that point has 1 dB,
        // for the hard curve only, from 18 dB of drive.
        const bool flat_top = flat_top_allowed && level >= -0.5 && measured > model_db;
        check((std::string(name) + " transfer").c_str(), level, model_db, measured, flat_top ? 1.0 : kToleranceDb);
    }

    // Harmonics of a -12 dBFS sine.
    auto q = make(make_saturator, all, fs);
    const Chans out = render(*q, sine(fs, f0, kHarmonicsRefDb, 1.0));
    const std::size_t count = 64 * 40, from = out[0].size() - count;
    const double fund = amplitude_at(out[0], from, count, f0, fs);
    float h[kHarmonicsCount];
    model->harmonics(snap, h, kHarmonicsCount);
    for (std::uint32_t k = 0; k < kHarmonicsCount; ++k) {
        const double measured = 20.0 * std::log10(std::fmax(1e-9, amplitude_at(out[0], from, count, f0 * double(k + 2), fs) / fund));
        // Under -70 dB the measurement is the oversampler's own residue.
        if (h[k] < -70.0f) continue;
        check((std::string(name) + " harmonic").c_str(), double(k + 2), h[k], measured, kToleranceDb);
    }
}

void saturator_cases() {
    saturator_case("saturator soft 12 dB", {{"shape", 0}, {"drive", 12}});
    saturator_case("saturator warm 18 dB", {{"shape", 1}, {"drive", 18}});
    saturator_case("saturator hard 24 dB", {{"shape", 2}, {"drive", 24}});
    saturator_case("saturator soft mix 60", {{"shape", 0}, {"drive", 20}, {"mix", 60}});
}

// ---- modulation ----------------------------------------------------------------

constexpr std::uint32_t kShapePoints = 33;

// The model's shape at kShapePoints evenly over one period.
void model_shape(const Processor& p, int channel, float* y) {
    const std::vector<float> v = values_of(p);
    p.response()->shape(ParamSnapshot{v.data(), static_cast<std::uint32_t>(v.size())}, channel, y, kShapePoints);
}

// Sample index of phase `phase` (cycles) of an LFO at `rate` Hz that starts at 0,
// `cycles` whole periods in (a delay's first period reads the line's silence).
std::size_t at_phase(double phase, double rate, double fs, double cycles = 0.0) {
    return static_cast<std::size_t>(std::lround((phase + cycles) * fs / rate));
}

void tremolo_case(const char* name, const std::vector<Setting>& settings, double depth) {
    constexpr double fs = 48000.0, rate = 4.0;
    std::vector<Setting> all = {{"rate", static_cast<float>(rate)}};
    all.insert(all.end(), settings.begin(), settings.end());
    auto p = make(make_tremolo, all, fs);
    Chans in(2, std::vector<float>(static_cast<std::size_t>(fs / rate) + 4, 0.5f));
    const Chans out = render(*p, in);
    float y[kShapePoints];
    model_shape(*p, 0, y);
    for (std::uint32_t i = 0; i < kShapePoints; ++i) {
        const double phase = double(i) / (kShapePoints - 1);
        const double g = out[0][at_phase(phase, rate, fs)] / 0.5;
        // g = 1 - depth (1 - u) / 2  =>  depth u = depth + 2 (g - 1)
        check(name, phase, y[i], depth + 2.0 * (g - 1.0), kShapeTolerance);
    }
}

// A ramp 0 .. 1: through a delay of d samples it comes out as (n - d) / N, so
// d(n) = n - N out(n).
Chans ramp(double fs, double seconds) {
    const auto n = static_cast<std::size_t>(fs * seconds);
    Chans in(2, std::vector<float>(n));
    for (std::size_t i = 0; i < n; ++i) in[0][i] = in[1][i] = static_cast<float>(double(i) / double(n));
    return in;
}

double delay_at(const Chans& out, std::size_t n, std::size_t total) {
    return double(n) - double(total) * out[0][n];
}

void chorus_case(const char* name, const std::vector<Setting>& settings, double centre_ms, double depth_ms) {
    constexpr double fs = 48000.0, rate = 2.0;
    std::vector<Setting> all = {{"rate", static_cast<float>(rate)}, {"voices", 1}, {"feedback", 0}, {"mix", 100}};
    all.insert(all.end(), settings.begin(), settings.end());
    auto p = make(make_chorus, all, fs);
    const Chans in = ramp(fs, 1.2);
    const Chans out = render(*p, in);
    float y[kShapePoints];
    model_shape(*p, 0, y);
    for (std::uint32_t i = 0; i < kShapePoints; ++i) {
        const double phase = double(i) / (kShapePoints - 1);
        const std::size_t n = at_phase(phase, rate, fs, 1.0);
        const double swing = (delay_at(out, n, in[0].size()) - centre_ms * fs * 1e-3) / (10.0 * fs * 1e-3);
        check(name, phase, y[i], swing, kShapeTolerance);
    }
    (void)depth_ms;
}

void flanger_case(const char* name, const std::vector<Setting>& settings, double delay_ms) {
    constexpr double fs = 48000.0, rate = 2.0;
    std::vector<Setting> all = {{"mode", 1}, {"rate", static_cast<float>(rate)}, {"feedback", 0}, {"mix", 100}};
    all.insert(all.end(), settings.begin(), settings.end());
    auto p = make(make_phaser, all, fs);
    const Chans in = ramp(fs, 1.2);
    const Chans out = render(*p, in);
    float y[kShapePoints];
    model_shape(*p, 0, y);
    for (std::uint32_t i = 0; i < kShapePoints; ++i) {
        const double phase = double(i) / (kShapePoints - 1);
        const std::size_t n = at_phase(phase, rate, fs, 1.0);
        // d = delay 2^(2 y): the sweep is two octaves at 100 % depth.
        const double d = delay_at(out, n, in[0].size());
        check(name, phase, y[i], 0.5 * std::log2(d / (delay_ms * fs * 1e-3)), kShapeTolerance);
    }
}

void modulation_cases() {
    tremolo_case("tremolo sine 50 %", {{"depth", 50}, {"shape", 0}}, 0.5);
    tremolo_case("tremolo triangle 100 %", {{"depth", 100}, {"shape", 1}}, 1.0);
    tremolo_case("tremolo soft square 80 %", {{"depth", 80}, {"shape", 2}}, 0.8);
    chorus_case("chorus sine", {{"depth", 4}, {"delay", 12}, {"shape", 0}}, 12.0, 4.0);
    chorus_case("chorus triangle", {{"depth", 6}, {"delay", 15}, {"shape", 1}}, 15.0, 6.0);
    flanger_case("flanger sine 50 %", {{"depth", 50}, {"delay", 2.0f}, {"shape", 0}}, 2.0);
    flanger_case("flanger triangle 80 %", {{"depth", 80}, {"delay", 1.0f}, {"shape", 1}}, 1.0);
}

// ---- delay ---------------------------------------------------------------------

// A 5 ms, 1 kHz Hann burst, peak 1: short enough to tell echoes apart, low
// enough that the feedback filters leave its peak alone.
Chans burst(double fs, double seconds) {
    const auto len = static_cast<std::size_t>(fs * seconds);
    Chans in(2, std::vector<float>(len, 0.0f));
    const auto bl = static_cast<std::size_t>(fs * 0.005);
    for (std::size_t i = 0; i < bl; ++i) {
        const double w = 0.5 - 0.5 * std::cos(2.0 * kPi * double(i) / double(bl));
        in[0][i] = in[1][i] = static_cast<float>(w * std::sin(2.0 * kPi * 1000.0 * double(i) / fs));
    }
    return in;
}

void delay_case(const char* name, const std::vector<Setting>& settings, double host_bpm = 0.0) {
    constexpr double fs = 48000.0;
    std::vector<Setting> all = {{"sync", 0}, {"link", 0}};
    all.insert(all.end(), settings.begin(), settings.end());
    auto p = make(make_delay, all, fs);
    const Chans in = burst(fs, 4.2);
    double peak_in = 0.0;
    for (float s : in[0]) peak_in = std::fmax(peak_in, std::fabs(s));
    RenderOptions opt;
    opt.transport.tempo_bpm = host_bpm;
    opt.transport.tempo_valid = host_bpm > 0.0;
    const Chans out = render(*p, in, {}, opt);
    const std::vector<float> v = values_of(*p);
    const ParamSnapshot snap{v.data(), static_cast<std::uint32_t>(v.size()), host_bpm};
    constexpr std::uint32_t kN = kResponsePoints;
    for (int ch = 0; ch < 2; ++ch) {
        float db[kN];
        p->response()->decay(snap, ch, db, kN);
        for (std::uint32_t i = 0; i < kN; ++i) {
            if (db[i] <= -45.0f) continue;
            const double t = double(i) / (kN - 1) * kDecaySeconds;
            const auto a = static_cast<std::size_t>(std::fmax(0.0, (t - 0.020) * fs));
            const auto b = std::min(out[ch].size(), static_cast<std::size_t>((t + 0.040) * fs));
            double peak = 0.0;
            for (std::size_t k = a; k < b; ++k) peak = std::fmax(peak, std::fabs(out[ch][k]));
            check(name, t, db[i], 20.0 * std::log10(std::fmax(1e-9, peak / peak_in)), kToleranceDb);
        }
    }
}

void delay_cases() {
    delay_case("delay stereo", {{"time_l", 300}, {"time_r", 500}, {"feedback", 40}, {"mix", 50}});
    delay_case("delay linked", {{"link", 1}, {"time_l", 420}, {"feedback", 60}, {"mix", 30}});
    delay_case("delay ping-pong", {{"time_l", 350}, {"time_r", 250}, {"feedback", 55}, {"mix", 45}, {"pingpong", 1}});
    delay_case("delay no feedback", {{"time_l", 200}, {"time_r", 700}, {"feedback", 0}, {"mix", 70}});
    // Tempo sync: 1/8 (index 8) left and 1/4 dotted (13) right. The Tempo
    // parameter says 140 and the host says 90: the graph must draw 90, as the
    // processor plays it; with no host tempo, the parameter.
    delay_case("delay sync host tempo", {{"sync", 1}, {"note_l", 8}, {"note_r", 13}, {"tempo", 140}, {"feedback", 45}, {"mix", 50}}, 90.0);
    delay_case("delay sync no host tempo", {{"sync", 1}, {"note_l", 8}, {"note_r", 13}, {"tempo", 140}, {"feedback", 45}, {"mix", 50}});
}

}  // namespace

int main(int argc, char** argv) {
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--verbose") == 0) verbose = true;
    }
    multiband_cases();
    saturator_cases();
    modulation_cases();
    delay_cases();
    if (failures != 0) {
        std::printf("native_response_shapes: %d point(s) outside tolerance\n", failures);
        return 1;
    }
    std::printf("native_response_shapes: all points within %.1f dB (shapes within %.2f)\n", kToleranceDb, kShapeTolerance);
    return 0;
}
