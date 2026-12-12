// SPDX-License-Identifier: GPL-3.0-or-later
//
// SONORA_DEHUM_WAV=<file>: a recording with hum on it (the owner's, never in
// the repository). Off by default and never in CI. Prints, per harmonic bin
// of the mains found, the level before and after, from the 50 or 60 Hz
// comb's own bins only (what the processor claims to remove), and the RMS
// before and after.
#include <cstdio>
#include <cstdlib>

#include "suite_common.h"

namespace sonora::native::suites::dehum_tests {

namespace {

// RMS in the bins n * f0 +- 1 Hz of the first channel over [from, to),
// n = 1..N, by direct projection at 0.5 Hz steps (one harmonic bin is 2 Hz
// wide, enough for a hum a fraction of a hertz off).
double comb_energy(const std::vector<float>& y, double f0, double fs, std::size_t from, std::size_t to) {
    double sum = 0.0;
    const int n = static_cast<int>(8000.0 / f0);
    for (int k = 1; k <= n; ++k) {
        for (double d = -1.0; d <= 1.0; d += 0.5) {
            const double a = tone_level(y, k * f0 + d, fs, from, to);
            sum += a * a;
        }
    }
    return std::sqrt(sum);
}

}  // namespace

void real_stem(Suite& s) {
    const char* path = std::getenv("SONORA_DEHUM_WAV");
    if (path == nullptr || *path == '\0') return;
    Chans in;
    double fs = 0.0;
    std::string err;
    if (!measure::read_wav_f32(path, in, fs, err)) {
        s.fail(std::string("SONORA_DEHUM_WAV: ") + err);
        return;
    }
    if (in.size() > 2) in.resize(2);
    const auto ch = static_cast<std::uint32_t>(in.size());
    for (double f0 : {50.0, 60.0}) {
        auto p = s.make();
        measure::apply(*p, {{"mains", f0 < 55.0 ? 1.0f : 2.0f}, {"depth", 40.0f}});
        p->prepare(fs, 128, ch);
        const Chans out = measure::render(*p, in);
        const std::size_t n = in[0].size();
        const std::size_t from = std::min(n / 2, static_cast<std::size_t>(5.0 * fs));
        const double before = comb_energy(in[0], f0, fs, from, n);
        const double after = comb_energy(out[0], f0, fs, from, n);
        char note[128];
        std::snprintf(note, sizeof note, "%.0f Hz comb bins, last %.1f s of channel 1", f0, static_cast<double>(n - from) / fs);
        s.info("SONORA_DEHUM_WAV comb energy before", db(before), "dB", note);
        s.info("SONORA_DEHUM_WAV comb energy after", db(after), "dB", note);
        s.info("SONORA_DEHUM_WAV total RMS before / after", db(measure::rms(out[0], from, n) / std::max(measure::rms(in[0], from, n), 1e-30)), "dB");
    }
}

}  // namespace sonora::native::suites::dehum_tests
