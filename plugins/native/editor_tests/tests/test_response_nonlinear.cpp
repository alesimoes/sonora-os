// SPDX-License-Identifier: GPL-3.0-or-later
//
// ADR-0272, slice D2: the analytic response each of these processors hands
// its editor must be what the processor does. The real processor is rendered
// through the measurement harness and compared with its model:
//   - tape (1 kHz), tube (1 kHz) and transformer (60 Hz), Harmonics: the peak
//     out for the peak in, and harmonics 2 to 8 of a -12 dBFS sine, against
//     transfer() and harmonics();
//   - reverb, Decay: the T30 of each octave band (125 Hz, 1 kHz, 8 kHz)
//     against the three-band reverberation time the curve is built from, and
//     the time the broadband backward integral reaches -20 dB against the
//     curve's, and the first bin of the tail against the pre-delay.
// The tolerance is per processor and says what the model leaves out (each
// model's header): the tape and the transformer run the processor's own chain
// and agree closely; the tube's graph is the mid-band static stage, so it is
// held to a wider figure that is printed with the report. The report prints a
// point only when it fails, or with --verbose.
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
#include "sonora/native/reverb.h"
#include "sonora/native/response_curves.h"
#include "sonora/native/tape.h"
#include "sonora/native/transformer.h"
#include "sonora/native/tube.h"

using namespace sonora;
using namespace sonora::native;
using namespace sonora::measure;

namespace {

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

void check(const std::string& what, double at, double model, double measured, double tol) {
    const double d = std::fabs(model - measured);
    const bool bad = !(d <= tol);
    if (bad) ++failures;
    if (bad || verbose)
        std::printf("%s %-40s at %9.3f: model %9.3f measured %9.3f diff %6.3f (tol %.2f)\n", bad ? "FAIL" : "  ok",
                    what.c_str(), at, model, measured, d, tol);
}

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

// How a steady sine is measured: its frequency, the whole cycles the DFT
// takes (an integer number of samples, so the bins fall on the harmonics),
// and the seconds rendered so the processor's state has settled.
struct Tone {
    double hz;
    std::size_t cycles;
    double seconds;
};

struct Tolerance {
    double transfer_db;
    double harmonic_db;
    double harmonic_floor_db;  // a harmonic the model puts under this is not compared
    // The loudest the stage's input may be (dB re 1 V at the stage, i.e. the
    // level plus the drive) for a point to be compared: above it the model
    // has left something out and says so (the tube's grid current). A large
    // number compares every point.
    double transfer_limit_db = 1000.0;
    double harmonic_limit_db = 1000.0;
};

float setting_of(const std::vector<Setting>& settings, const char* id, float fallback) {
    for (const Setting& s : settings)
        if (std::strcmp(s.id, id) == 0) return s.value;
    return fallback;
}

void nonlinear_case(const std::string& name, const Make& f, const std::vector<Setting>& settings, const Tone& tone,
                    const Tolerance& tol) {
    constexpr double fs = 48000.0;
    auto p = make(f, settings, fs);
    const std::vector<float> v = values_of(*p);
    const ParamSnapshot snap{v.data(), static_cast<std::uint32_t>(v.size())};
    const ResponseModel* model = p->response();
    const double drive_db = setting_of(settings, "drive", 0.0f);

    for (double level : {-48.0, -36.0, -24.0, -12.0, -6.0, 0.0}) {
        if (level + drive_db > tol.transfer_limit_db) continue;
        auto q = make(f, settings, fs);
        const Chans out = render(*q, sine(fs, tone.hz, level, tone.seconds));
        const auto count = static_cast<std::size_t>(std::llround(fs / tone.hz)) * tone.cycles;
        const double measured = 20.0 * std::log10(half_span(out[0], out[0].size() - count));
        const float in_db = static_cast<float>(level);
        float model_db = 0.0f;
        model->transfer(snap, &in_db, &model_db, 1);
        check(name + " transfer", level, model_db, measured, tol.transfer_db);
    }

    if (kHarmonicsRefDb + drive_db > tol.harmonic_limit_db) return;
    auto q = make(f, settings, fs);
    const Chans out = render(*q, sine(fs, tone.hz, kHarmonicsRefDb, tone.seconds));
    const std::size_t count = static_cast<std::size_t>(std::llround(fs / tone.hz)) * tone.cycles;
    const std::size_t from = out[0].size() - count;
    const double fund = amplitude_at(out[0], from, count, tone.hz, fs);
    float h[kHarmonicsCount];
    model->harmonics(snap, h, kHarmonicsCount);
    for (std::uint32_t k = 0; k < kHarmonicsCount; ++k) {
        const double measured =
            20.0 * std::log10(std::fmax(1e-9, amplitude_at(out[0], from, count, tone.hz * double(k + 2), fs) / fund));
        if (h[k] < tol.harmonic_floor_db) continue;
        check(name + " harmonic", double(k + 2), h[k], measured, tol.harmonic_db);
    }
}

// ---- tape ------------------------------------------------------------------------

void tape_cases() {
    // Standard quality (4x), the oversampling the model's chain runs at. The
    // default voicing is Open (ADR-0369), the first rows; Classic is held
    // by the last two.
    const Tone tone{1000.0, 40, 0.5};
    const Tolerance tol{0.5, 0.5, -70.0};
    nonlinear_case("tape 15 ips drive 6", make_tape, {{"quality", 1}, {"bump", 0}, {"output", 0}, {"drive", 6}}, tone, tol);
    nonlinear_case("tape 15 ips drive 18", make_tape, {{"quality", 1}, {"bump", 0}, {"output", 0}, {"drive", 18}}, tone, tol);
    nonlinear_case("tape 7.5 ips IEC drive 12", make_tape,
                   {{"quality", 1}, {"bump", 0}, {"speed", 0}, {"eq", 1}, {"drive", 12}, {"output", -3}}, tone, tol);
    nonlinear_case("tape 30 ips drive 24", make_tape, {{"quality", 1}, {"bump", 0}, {"output", 0}, {"speed", 2}, {"drive", 24}}, tone, tol);
    nonlinear_case("tape classic 15 ips drive 6", make_tape, {{"voicing", 0}, {"quality", 1}, {"bump", 0}, {"output", 0}, {"drive", 6}}, tone, tol);
    nonlinear_case("tape classic 15 ips drive 18", make_tape, {{"voicing", 0}, {"quality", 1}, {"bump", 0}, {"output", 0}, {"drive", 18}}, tone, tol);
}

// ---- tube ------------------------------------------------------------------------

void tube_cases() {
    // The graph is the mid-band static stage: grid current, and the bias shift
    // it makes through the coupling capacitor, are not in it (tube_response.cpp).
    // Measured against the processor (--verbose): up to 1 V peak at the stage
    // the transfer is within 0.2 dB and the harmonics within 0.6 dB; at 2 V
    // the processor compresses 2.3 dB more than the graph. So a transfer point
    // is compared up to 0 dB (1 V) at the stage and the harmonics up to -5 dB.
    const Tone tone{1000.0, 40, 0.5};
    Tolerance tol{0.5, 1.0, -70.0};
    tol.transfer_limit_db = 0.0;
    tol.harmonic_limit_db = -5.0;
    nonlinear_case("tube drive 0", make_tube, {{"quality", 2}, {"drive", 0}}, tone, tol);
    nonlinear_case("tube drive 6", make_tube, {{"quality", 2}, {"drive", 6}}, tone, tol);
    nonlinear_case("tube drive 12 mix 70", make_tube, {{"quality", 2}, {"drive", 12}, {"mix", 70}}, tone, tol);
    nonlinear_case("tube drive 6 auto level off", make_tube, {{"quality", 2}, {"drive", 6}, {"auto_level", 0}, {"output", -6}}, tone, tol);
}

// ---- transformer -----------------------------------------------------------------

void transformer_cases() {
    // 60 Hz, the model's reference. The loop is slow to settle: 1.5 s.
    const Tone tone{60.0, 12, 1.5};
    const Tolerance tol{0.5, 0.6, -50.0};
    nonlinear_case("transformer small drive 12", make_transformer, {{"core", 0}, {"drive", 12}}, tone, tol);
    nonlinear_case("transformer small drive 24", make_transformer, {{"core", 0}, {"drive", 24}, {"output", -4}}, tone, tol);
    nonlinear_case("transformer line drive 24", make_transformer, {{"core", 1}, {"drive", 24}}, tone, tol);
    nonlinear_case("transformer large drive 6", make_transformer, {{"core", 2}, {"drive", 6}}, tone, tol);
}

// ---- reverb ----------------------------------------------------------------------

// The impulse response of the reverb's wet path, left channel.
std::vector<float> impulse_response(const std::vector<Setting>& settings, double fs, double seconds) {
    std::vector<Setting> all = {{"mix", 100}, {"width", 100}};
    all.insert(all.end(), settings.begin(), settings.end());
    auto p = make(make_reverb, all, fs);
    Chans in(2, std::vector<float>(static_cast<std::size_t>(seconds * fs), 0.0f));
    in[0][0] = in[1][0] = 1.0f;
    return render(*p, in)[0];
}

void reverb_case(const std::string& name, const std::vector<Setting>& settings, double decay, double low_ratio,
                 double high_ratio, double predelay_ms) {
    constexpr double fs = 48000.0;
    const std::vector<float> ir = impulse_response(settings, fs, 2.0 * decay * std::fmax(1.0, low_ratio) + 1.0);
    auto p = make(make_reverb, settings, fs);
    const std::vector<float> v = values_of(*p);
    const ParamSnapshot snap{v.data(), static_cast<std::uint32_t>(v.size())};
    float db[kResponsePoints];
    p->response()->decay(snap, 0, db, kResponsePoints);

    // The premise of the curve: the processor's T30 in each octave band is
    // Decay times the band's ratio.
    check(name + " T30 125 Hz", 125.0, decay * low_ratio, t30_seconds(ir, fs, 125.0), 0.15 * decay * low_ratio);
    check(name + " T30 1 kHz", 1000.0, decay, t30_seconds(ir, fs, 1000.0), 0.15 * decay);
    // 8 kHz: the octave band 5.7 to 11.3 kHz starts at the 5 kHz crossover,
    // whose shelf is gradual, so the band reads a little long (0.69 s for 0.6).
    check(name + " T30 8 kHz", 8000.0, decay * high_ratio, t30_seconds(ir, fs, 8000.0), 0.2 * decay * high_ratio);

    // The tail begins where the pre-delay ends: the first bin above the floor.
    std::uint32_t first = 0;
    while (first < kResponsePoints && db[first] <= kDecayFloorDb) ++first;
    const double bin = kDecaySeconds / double(kResponsePoints - 1);
    check(name + " onset", predelay_ms, double(first) * bin * 1e3, predelay_ms, bin * 1e3);

    // The curve is the shape of the energy, which the broadband backward
    // integral shows for a tail made of one decay: with the three ratios at 1
    // the curve falls 20 dB in a third of T60.
    if (low_ratio == 1.0 && high_ratio == 1.0) {
        std::vector<double> edc;
        t30_seconds(ir, fs, 0.0, &edc);
        std::size_t k = 0;
        while (k < edc.size() && edc[k] > -20.0) ++k;
        const double measured = double(k) / fs - predelay_ms * 1e-3;
        std::uint32_t m = first;
        while (m < kResponsePoints && db[m] > -20.0f) ++m;
        const double model = double(m) * bin - predelay_ms * 1e-3;
        check(name + " -20 dB time", 20.0, model, measured, std::fmax(0.12 * decay / 3.0, bin));
    }
}

void reverb_cases() {
    reverb_case("reverb flat 1.2 s", {{"decay", 1.2f}, {"low_ratio", 1.0f}, {"high_ratio", 1.0f}, {"predelay", 40}}, 1.2,
                1.0, 1.0, 40.0);
    reverb_case("reverb 3-band 1.5 s", {{"decay", 1.5f}, {"low_ratio", 1.5f}, {"high_ratio", 0.4f}, {"predelay", 100}},
                1.5, 1.5, 0.4, 100.0);
}

}  // namespace

int main(int argc, char** argv) {
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--verbose") == 0) verbose = true;
    }
    tape_cases();
    tube_cases();
    transformer_cases();
    reverb_cases();
    if (failures != 0) {
        std::printf("native_response_nonlinear: %d point(s) outside tolerance\n", failures);
        return 1;
    }
    std::printf("native_response_nonlinear: all points within tolerance\n");
    return 0;
}
