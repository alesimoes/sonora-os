// SPDX-License-Identifier: GPL-3.0-or-later
#include "model_run.h"

#include <cmath>

#include "sonora/dsp/math.h"

namespace sonora::native::suites::amp_heads {

bool Cascade::prepare(const amp::HeadSpec& h, std::uint32_t last, double fs, const Controls& controls,
                      std::string& error) {
    cell_.clear();
    double rest = 0.0;
    for (std::uint32_t i = 0; i <= last; ++i) {
        const dsp::CircuitSpec& spec = cell_of(h, i);
        dsp::CircuitCell cell;
        const char* why = "";
        if (!cell.prepare(spec, fs, rest, controls.data(), amp::kHeadKnobCount, &why)) {
            error = std::string(spec.name) + ": " + why;
            return false;
        }
        rest = cell.rest_voltage(spec.output[0]);
        cell_.push_back(std::move(cell));
    }
    return true;
}

void Cascade::step(double in, double* out) noexcept {
    for (dsp::CircuitCell& c : cell_) {
        c.solve(in, 0.0, out);
        c.commit();
        in = out[0];
    }
}

// All the tones at once: the circuit is linear at this size.
Numbers small_signal_levels(const std::function<void(double, double*)>& step, double fs, double rest_in,
                            double amplitude, std::size_t outputs) {
    const auto settle = static_cast<std::size_t>(0.3 * fs), window = static_cast<std::size_t>(0.1 * fs);
    std::vector<double> re(outputs * kAcPoints, 0.0), im(outputs * kAcPoints, 0.0);
    for (std::size_t n = 0; n < settle + window; ++n) {
        const double t = dsp::kTwoPi * static_cast<double>(n) / fs;
        double in = rest_in;
        // Phases spread so the sum's peak stays near a few tones'.
        for (std::size_t k = 0; k < kAcPoints; ++k)
            in += amplitude * std::sin(kAcHz[k] * t + static_cast<double>(k * k));
        double out[dsp::kMaxOutputs] = {};
        step(in, out);
        if (n < settle) continue;
        for (std::size_t o = 0; o < outputs; ++o)
            for (std::size_t k = 0; k < kAcPoints; ++k) {
                re[o * kAcPoints + k] += out[o] * std::cos(kAcHz[k] * t);
                im[o * kAcPoints + k] += out[o] * std::sin(kAcHz[k] * t);
            }
    }
    Numbers db;
    for (std::size_t i = 0; i < re.size(); ++i)
        db.push_back(level_db(2.0 * std::hypot(re[i], im[i]) / (static_cast<double>(window) * amplitude)));
    return db;
}

}  // namespace sonora::native::suites::amp_heads
