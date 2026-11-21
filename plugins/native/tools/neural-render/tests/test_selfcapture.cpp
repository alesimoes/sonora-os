// SPDX-License-Identifier: GPL-3.0-or-later
//
// "Sonora Tube Drive (neural)" against its truth (plan ai.neural_models §7,
// ADR-0322). The truth is our own tube stage (plugins/native/tube) at the
// settings the capture was trained at; the held-out signals are the job's
// "test" set, a seeded generator and not a recording, so no ear is needed:
//   - error-to-signal ratio over the whole set <= 0.01 (the target of the
//     plan; 0.02 would be the hard fail);
//   - third-octave levels 80 Hz - 8 kHz within 1 dB on the noise segment;
//   - THD of a 1 kHz sine at -12, -6 and 0 dBFS within 1 dB of the truth;
//   - the capture's output on a fixed 0.5 s input equals the committed golden
//     to 1e-6, so a kernel change is caught;
//   - class E (ADR-0011 §3.5): per-block cost at 128 frames and 48 kHz, with
//     a load-independent relaxed bound (the median against class E's 250 us
//     p99.9), the real figures printed.
//
//   test_native_neural_selfcapture JOB.json CAPTURE.nam GOLDEN.f32 [--write-golden]
#include <algorithm>
#include <chrono>
#include <cmath>
#include <complex>
#include <cstdint>
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "sonora/dsp/fft.h"
#include "sonora/dsp/neural/lstm.h"
#include "sonora/ampcab/nam_file.h"
#include "sonora/neural_render/render.h"

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            return 1;                                                            \
        }                                                                        \
    } while (0)

namespace {

using namespace sonora;
using neural_render::Job;
using neural_render::SignalSpec;

constexpr double kFs = 48000.0;
constexpr double kEsrTarget = 0.01;
constexpr double kBandTolDb = 1.0;
constexpr double kThdTolDb = 1.0;
constexpr double kGoldenTol = 1e-6;
constexpr std::size_t kGoldenFrames = 24000;  // 0.5 s: 96 000 bytes

struct Args {
    std::string job, nam, golden;
    bool write_golden = false;
};

double esr(const std::vector<float>& truth, const std::vector<float>& got) {
    double num = 0.0, den = 0.0;
    for (std::size_t i = 0; i < truth.size(); ++i) {
        const double d = static_cast<double>(truth[i]) - got[i];
        num += d * d;
        den += static_cast<double>(truth[i]) * truth[i];
    }
    return num / std::max(den, 1e-30);
}

// Welch power spectrum (Hann, 8192, 50 % overlap) summed into third-octave
// bands (IEC 61260 base-ten centres), in dB. Bins whose centre falls in
// [fc 2^-1/6, fc 2^1/6) belong to the band.
std::vector<double> third_octave_db(const std::vector<float>& x, const std::vector<double>& centres) {
    constexpr std::uint32_t n = 8192;
    dsp::RealFft fft;
    fft.prepare(n);
    std::vector<double> win(n), buf(n), psd(n / 2 + 1, 0.0);
    std::vector<std::complex<double>> spec(n / 2 + 1);
    for (std::uint32_t i = 0; i < n; ++i) win[i] = 0.5 - 0.5 * std::cos(2.0 * 3.14159265358979323846 * i / n);
    for (std::size_t at = 0; at + n <= x.size(); at += n / 2) {
        for (std::uint32_t i = 0; i < n; ++i) buf[i] = x[at + i] * win[i];
        fft.forward(buf.data(), spec.data());
        for (std::uint32_t k = 0; k <= n / 2; ++k) psd[k] += std::norm(spec[k]);
    }
    std::vector<double> out;
    for (double fc : centres) {
        const double lo = fc / std::pow(2.0, 1.0 / 6.0), hi = fc * std::pow(2.0, 1.0 / 6.0);
        double e = 0.0;
        for (std::uint32_t k = 1; k <= n / 2; ++k) {
            const double f = k * kFs / n;
            if (f >= lo && f < hi) e += psd[k];
        }
        out.push_back(10.0 * std::log10(std::max(e, 1e-300)));
    }
    return out;
}

// THD of a steady 1 kHz sine: harmonics 2..10 against the fundamental, from
// direct DFT at the exact bins (the analysis window holds whole cycles).
double thd_db(const std::vector<float>& y, std::size_t from, std::size_t len, double f0) {
    auto mag = [&](double f) {
        std::complex<double> s = 0.0;
        for (std::size_t i = 0; i < len; ++i) {
            const double ph = -2.0 * 3.14159265358979323846 * f * static_cast<double>(i) / kFs;
            s += static_cast<double>(y[from + i]) * std::complex<double>(std::cos(ph), std::sin(ph));
        }
        return std::abs(s);
    };
    const double fund = mag(f0);
    double h = 0.0;
    for (int k = 2; k <= 10; ++k) {
        const double m = mag(f0 * k);
        h += m * m;
    }
    return 10.0 * std::log10(std::max(h, 1e-300) / (fund * fund));
}

std::vector<float> read_f32(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    std::vector<float> x;
    unsigned char b[4];
    while (f.read(reinterpret_cast<char*>(b), 4)) {  // little-endian on disk whatever the host
        const std::uint32_t u = static_cast<std::uint32_t>(b[0]) | (static_cast<std::uint32_t>(b[1]) << 8) |
                                (static_cast<std::uint32_t>(b[2]) << 16) | (static_cast<std::uint32_t>(b[3]) << 24);
        float v;
        std::memcpy(&v, &u, sizeof v);
        x.push_back(v);
    }
    return x;
}

bool write_f32(const std::string& path, const std::vector<float>& x) {
    std::ofstream f(path, std::ios::binary);
    for (float v : x) {
        std::uint32_t u;
        std::memcpy(&u, &v, sizeof u);
        const unsigned char b[4] = {static_cast<unsigned char>(u), static_cast<unsigned char>(u >> 8),
                                    static_cast<unsigned char>(u >> 16), static_cast<unsigned char>(u >> 24)};
        f.write(reinterpret_cast<const char*>(b), 4);
    }
    return static_cast<bool>(f);
}

bool read_text(const std::string& path, std::string* out) {
    std::ifstream f(path, std::ios::binary);
    if (!f) return false;
    std::ostringstream ss;
    ss << f.rdbuf();
    *out = ss.str();
    return true;
}

// The 0.5 s input of the golden: our own plucked strings, a fixed seed.
std::vector<float> golden_input() {
    SignalSpec s;
    s.kind = "pluck";
    s.notes = 2;
    s.seconds = 0.25;
    s.seed = 424242;
    s.midi_min = 45;
    s.midi_max = 69;
    s.dbfs_min = -24.0;
    s.dbfs_max = -3.0;
    std::vector<float> x = neural_render::synthesize(s, kFs);
    x.resize(kGoldenFrames, 0.0f);
    return x;
}

struct Truth {
    std::vector<float> in, truth, capture;
};

bool render_pair(const Job& job, const std::vector<float>& in, const std::string& nam, Truth* t, std::string* err) {
    neural_render::Rendered r;
    if (!neural_render::render_through(job, in, &r, err)) return false;
    t->in = in;
    t->truth = r.out;
    double rate = 0.0;
    if (!neural_render::run_nam(nam, in, 128, false, &t->capture, &rate, err)) return false;
    return rate == job.rate;
}

int test_esr(const Job& job, const Args& a, std::vector<float>* noise_truth, std::vector<float>* noise_cap) {
    const neural_render::SetSpec* test = nullptr;
    for (const auto& s : job.sets)
        if (s.name == "test") test = &s;
    CHECK(test != nullptr);
    std::string err;
    Truth all;
    CHECK(render_pair(job, neural_render::build_set(*test, job.rate, job.gap_seconds), a.nam, &all, &err));
    const double e = esr(all.truth, all.capture);
    std::printf("held-out set: %.1f s, ESR %.5f (target %.2f)\n", static_cast<double>(all.in.size()) / kFs, e, kEsrTarget);
    CHECK(e <= kEsrTarget);
    // The noise entry of the set, rendered alone, for the band levels.
    for (const SignalSpec& s : test->signals) {
        if (s.kind != "noise") continue;
        neural_render::SetSpec one;
        one.name = "noise";
        one.signals = {s};
        Truth n;
        CHECK(render_pair(job, neural_render::build_set(one, job.rate, job.gap_seconds), a.nam, &n, &err));
        *noise_truth = n.truth;
        *noise_cap = n.capture;
    }
    return 0;
}

int test_bands(const std::vector<float>& truth, const std::vector<float>& cap) {
    CHECK(truth.size() > 16384);
    std::vector<double> centres;
    for (int k = 19; k <= 39; ++k) centres.push_back(std::pow(10.0, k / 10.0));  // 79.4 Hz .. 7943 Hz
    const std::vector<double> a = third_octave_db(truth, centres), b = third_octave_db(cap, centres);
    double worst = 0.0;
    for (std::size_t i = 0; i < centres.size(); ++i) worst = std::max(worst, std::fabs(a[i] - b[i]));
    std::printf("third-octave levels 80 Hz - 8 kHz: worst difference %.3f dB (limit %.1f)\n", worst, kBandTolDb);
    CHECK(worst <= kBandTolDb);
    return 0;
}

int test_thd(const Job& job, const Args& a) {
    for (double level : {-12.0, -6.0, 0.0}) {
        SignalSpec s;
        s.kind = "sine";
        s.f1 = 1000.0;
        s.dbfs = s.dbfs_to = level;
        s.seconds = 1.0;
        neural_render::SetSpec set;
        set.name = "sine";
        set.signals = {s};
        Truth t;
        std::string err;
        CHECK(render_pair(job, neural_render::build_set(set, kFs, 0.25), a.nam, &t, &err));
        // 0.5 s from 0.5 s in: whole cycles (500), past the fade and the settling.
        const std::size_t from = static_cast<std::size_t>(0.75 * kFs), len = 24000;
        const double d = thd_db(t.truth, from, len, 1000.0) - thd_db(t.capture, from, len, 1000.0);
        std::printf("THD at %+.0f dBFS, 1 kHz: truth %.2f dB, capture %.2f dB (difference %.2f, limit %.1f)\n", level,
                    thd_db(t.truth, from, len, 1000.0), thd_db(t.capture, from, len, 1000.0), d, kThdTolDb);
        CHECK(std::fabs(d) <= kThdTolDb);
    }
    return 0;
}

int test_golden(const Args& a) {
    const std::vector<float> in = golden_input();
    std::vector<float> out;
    double rate = 0.0;
    std::string err;
    CHECK(neural_render::run_nam(a.nam, in, 128, false, &out, &rate, &err));
    if (a.write_golden) {
        CHECK(write_f32(a.golden, out));
        std::printf("wrote %s (%zu frames)\n", a.golden.c_str(), out.size());
        return 0;
    }
    const std::vector<float> ref = read_f32(a.golden);
    CHECK(ref.size() == kGoldenFrames && out.size() == kGoldenFrames);
    double worst = 0.0;
    for (std::size_t i = 0; i < ref.size(); ++i) worst = std::max(worst, std::fabs(static_cast<double>(out[i]) - ref[i]));
    std::printf("golden 0.5 s: max abs difference %.3g (limit %.0e)\n", worst, kGoldenTol);
    CHECK(worst <= kGoldenTol);
    return 0;
}

// Class E (ADR-0011 §3.5): p99.9 <= 250 us and max <= 500 us per 128-frame
// block, measured on a quiet machine. A test on a shared runner cannot hold
// those; the median can be held to the p99.9 figure with a wide margin, and
// all four numbers are printed for the record.
int test_class_e(const Args& a) {
    ampcab::NamModel m;
    std::string err;
    CHECK(ampcab::read_nam_file(a.nam, &m, &err));
    CHECK(m.architecture == "LSTM");
    dsp::neural::Lstm net;
    CHECK(net.load(m.lstm, m.weights, &err));
    net.prepare(128, m.sample_rate);
    std::vector<float> in = golden_input(), out(128);
    std::vector<double> us;
    const int blocks = std::getenv("SONORA_DSP_QUICK") != nullptr ? 1500 : 6000;
    for (int b = 0; b < blocks; ++b) {
        const float* src = in.data() + (static_cast<std::size_t>(b) * 128) % (in.size() - 128);
        const auto t0 = std::chrono::steady_clock::now();
        net.process(src, out.data(), 128);
        const auto t1 = std::chrono::steady_clock::now();
        us.push_back(std::chrono::duration<double, std::micro>(t1 - t0).count());
    }
    std::sort(us.begin(), us.end());
    const double p50 = us[us.size() / 2], p999 = us[static_cast<std::size_t>(us.size() * 0.999)], mx = us.back();
    std::printf("class E, %s kernel, q128 at 48 kHz: p50 %.1f us, p99.9 %.1f us, max %.1f us (class: p99.9 <= 250, max <= 500)\n",
                net.kernels_name(), p50, p999, mx);
    CHECK(p50 <= 250.0);
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 4) {
        std::fprintf(stderr, "usage: test_native_neural_selfcapture JOB.json CAPTURE.nam GOLDEN.f32 [--write-golden]\n");
        return 2;
    }
    Args a;
    a.job = argv[1];
    a.nam = argv[2];
    a.golden = argv[3];
    a.write_golden = argc > 4 && std::string(argv[4]) == "--write-golden";
    std::string text, err;
    Job job;
    if (!read_text(a.job, &text) || !neural_render::parse_job(text, &job, &err)) {
        std::fprintf(stderr, "cannot read the job: %s\n", err.c_str());
        return 2;
    }
    if (a.write_golden) return test_golden(a);
    std::vector<float> nt, nc;
    if (int rc = test_esr(job, a, &nt, &nc)) return rc;
    if (int rc = test_bands(nt, nc)) return rc;
    if (int rc = test_thd(job, a)) return rc;
    if (int rc = test_golden(a)) return rc;
    if (int rc = test_class_e(a)) return rc;
    std::printf("native_neural_selfcapture: ok\n");
    return 0;
}
