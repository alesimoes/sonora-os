// SPDX-License-Identifier: GPL-3.0-or-later
//
// The one magnitude of cab_model.h: the box's alignment and the two published
// curves on the field of cab_field.h, and its minimum-phase response.
//
// A speaker's curve may be written in dB re anything (dB SPL as printed, re
// its sensitivity, re 400 Hz): only its shape counts, because the result is
// levelled to 0 dB and every source in the field is the same speaker.
#include "cab_model.h"

#include <algorithm>
#include <cmath>
#include <complex>

#include "cab_field.h"
#include "cab_load.h"
#include "sonora/dsp/fft.h"
#include "sonora/dsp/math.h"
#include "sonora/native/cab.h"

namespace sonora::native::cab {

namespace {

constexpr double kMinHz = 5.0;
constexpr double kFloorDb = -90.0;  // bounds the cepstrum below the stop band
// Past a curve's last point, dB an octave: a cone's and a capsule's mass.
constexpr double kSpeakerFall = 24.0, kMicFall = 12.0;
// 3 Hz a bin at 96 kHz: at 12 Hz the low end between two bins came out half a
// decibel off the curve, whatever the length kept.
constexpr std::uint32_t kFftSize = 32768;
constexpr double kSeconds = 0.060, kFadeSeconds = 0.010;

// A second-order high-pass, the small-signal low end of a driver in free air
// or in a sealed box (R. H. Small 1972).
struct HighPass {
    double f0 = 0.0, q = 0.7;
    double db(double hz) const noexcept {
        const double x = hz / f0, a = 1.0 - x * x, b = x / q;
        return 20.0 * std::log10(x * x / std::sqrt(a * a + b * b));
    }
};

std::uint32_t points(const CurvePoint* c) noexcept {
    std::uint32_t n = 0;
    while (n < kMaxCurvePoints && c[n].hz > 0.0) ++n;
    return n;
}

// Straight lines on a logarithmic frequency axis between the points less
// `under` there, plus `under` here. So at the points it is the curve, and
// outside them it goes as `under` does; above the last it also falls.
template <class Under>
double curve_db(const CurvePoint* c, std::uint32_t n, double hz, double fall, Under under) noexcept {
    const auto rest = [&](std::uint32_t i) { return c[i].db - under(c[i].hz); };
    if (hz <= c[0].hz) return rest(0) + under(hz);
    for (std::uint32_t i = 1; i < n; ++i) {
        if (hz <= c[i].hz) {
            const double t = std::log(hz / c[i - 1].hz) / std::log(c[i].hz / c[i - 1].hz);
            return rest(i - 1) + t * (rest(i) - rest(i - 1)) + under(hz);
        }
    }
    return rest(n - 1) + under(hz) - fall * std::log2(hz / c[n - 1].hz);
}

struct Parts {
    SpeakerModel speaker;
    BoxModel box;
    MicModel mic;
    const cabinets::CabinetInfo* cabinet = nullptr;
    MicPlacement placement;
    bool mic_on = true;
};

bool parts_of(const CabSetup& s, Parts& out) noexcept {
    const cabinets::CabinetInfo* c = cabinets::cabinet(s.cabinet);
    if (c == nullptr || s.cabinet < cabinets::kFirstShape) return false;
    const std::uint32_t speaker =
        s.speaker >= 1 && s.speaker <= cabinets::kSpeakerCount ? s.speaker : c->matched;
    out.cabinet = c;
    out.speaker = kSpeakerModels[speaker - 1]();
    out.box = kBoxModels[s.cabinet - cabinets::kFirstShape]();
    out.mic = kMicModels[s.mic < cabinets::kMicCount ? s.mic : 0]();
    out.mic_on = s.mic_on;
    if (!s.mic_on) out.mic.gradient.v = 0.0;
    const double cm = std::isfinite(s.distance_cm) ? s.distance_cm : cabinets::kDefaultDistanceCm;
    out.placement = {out.mic.gradient.v, out.mic.curve_metres.v,
                     cabinets::kSpots[s.position < cabinets::kSpotCount ? s.position : 1].radius,
                     std::clamp(cm, cabinets::kMinDistanceCm, cabinets::kMaxDistanceCm)};
    return points(out.speaker.on_axis) > 0 && points(out.mic.on_axis) > 0 && out.speaker.fs_hz.v > 0.0 &&
           out.speaker.q_total.v > 0.0 && out.speaker.cone_radius_m.v > 0.0 && out.box.width_m.v > 0.0 &&
           out.box.height_m.v > 0.0 && out.box.litres_per_speaker.v > 0.0 && out.box.leak_q.v > 0.0;
}

// The whole model, not yet levelled.
class Model {
public:
    explicit Model(const Parts& p) noexcept
        : parts_(p), field_(p.speaker, p.box, *p.cabinet, p.placement), speaker_points_(points(p.speaker.on_axis)),
          mic_points_(points(p.mic.on_axis)) {
        const SpeakerModel& s = p.speaker;
        free_ = {s.fs_hz.v, s.q_total.v};
        boxed_ = free_;
        // An open back traps no air: the cone keeps its free resonance, and
        // the rear wave in the field takes the lows. Litres and leak are a
        // closed box's.
        if (p.cabinet->back == cabinets::Back::Closed) {
            const double stiffer = box_stiffening(s, p.box, p.cabinet->back);
            boxed_ = {s.fs_hz.v * stiffer, 1.0 / (1.0 / (s.q_total.v * stiffer) + 1.0 / p.box.leak_q.v)};
        }
    }

    double db(double hz) const noexcept {
        const double f = hz > kMinHz ? hz : kMinHz;  // also a NaN
        const double speaker = curve_db(parts_.speaker.on_axis, speaker_points_, f, kSpeakerFall,
                                        [this](double at) { return free_.db(at); });
        const double mic = parts_.mic_on
                               ? curve_db(parts_.mic.on_axis, mic_points_, f, kMicFall, [](double) { return 0.0; })
                               : 0.0;
        return speaker + boxed_.db(f) - free_.db(f) + mic + 20.0 * std::log10(field_.magnitude(f) + 1e-12);
    }

    // What db() has too much of for the average power from 100 Hz to 5 kHz,
    // 24 points an octave, to be 0 dB.
    double level_db() const noexcept {
        double sum = 0.0;
        int count = 0;
        for (double f = 100.0; f <= 5000.0; f *= std::exp2(1.0 / 24.0)) {
            sum += std::pow(10.0, db(f) / 10.0);
            ++count;
        }
        return 10.0 * std::log10(sum / count);
    }

private:
    const Parts& parts_;
    CabField field_;
    std::uint32_t speaker_points_, mic_points_;
    HighPass free_, boxed_;
};

// The minimum-phase impulse response of a magnitude, by the folded real
// cepstrum (Oppenheim and Schafer, Discrete-Time Signal Processing, ch. 13).
std::vector<float> minimum_phase(const Model& model) {
    dsp::Fft fft;
    if (!fft.prepare(kFftSize)) return {};
    const double level = model.level_db();
    const double nepers = std::log(10.0) / 20.0;
    std::vector<std::complex<double>> x(kFftSize);
    for (std::uint32_t k = 0; k <= kFftSize / 2; ++k) {
        const double db = model.db(k * kBuiltinRate / kFftSize) - level;
        x[k] = std::max(db, kFloorDb) * nepers;
        if (k > 0 && k < kFftSize / 2) x[kFftSize - k] = x[k];
    }
    fft.inverse(x.data());
    for (std::uint32_t n = 1; n < kFftSize / 2; ++n) {
        x[n] = 2.0 * x[n].real();
        x[kFftSize - n] = 0.0;
    }
    x[0] = x[0].real();
    x[kFftSize / 2] = x[kFftSize / 2].real();
    fft.forward(x.data());
    for (auto& v : x) v = std::exp(v);
    fft.inverse(x.data());

    const auto frames = static_cast<std::size_t>(std::lround(kSeconds * kBuiltinRate));
    const auto fade = static_cast<std::size_t>(std::lround(kFadeSeconds * kBuiltinRate));
    std::vector<float> h(frames);
    for (std::size_t i = 0; i < frames; ++i) {
        double v = x[i].real();
        if (i + fade >= frames) {
            const double u = static_cast<double>(frames - i) / static_cast<double>(fade);
            v *= 0.5 - 0.5 * std::cos(dsp::kPi * u);
        }
        h[i] = static_cast<float>(v);
    }
    return h;
}

}  // namespace

bool miked_magnitude_db(const CabSetup& s, const float* hz, float* db, std::uint32_t n) noexcept {
    Parts parts;
    if (!parts_of(s, parts)) return false;
    const Model model(parts);
    const double level = model.level_db();
    for (std::uint32_t i = 0; i < n; ++i) db[i] = static_cast<float>(model.db(hz[i]) - level);
    return true;
}

std::vector<float> miked_response(const CabSetup& s) {
    Parts parts;
    if (!parts_of(s, parts)) return {};
    return minimum_phase(Model(parts));
}

}  // namespace sonora::native::cab
