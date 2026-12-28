// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/native/saturator.h"

#include <cmath>
#include <vector>

#include "sonora/dsp/delay_line.h"
#include "sonora/dsp/level_match.h"
#include "sonora/dsp/math.h"
#include "sonora/dsp/oversampling.h"
#include "sonora/native/processor_base.h"
#include "saturator_curves.h"

namespace sonora::native {

namespace {

using namespace saturator;
using namespace saturator_curves;

const char* const kShapes[] = {"soft", "warm", "hard"};
const char* const kModes[] = {"saturate", "exciter"};
const char* const kOffOn[] = {"off", "on"};
const char* const kQualities[] = {"eco (2x)", "standard (4x)", "high (8x)", "off (no latency)"};

const ParamInfo kParams[kParamCount] = {
    kBypassParam,
    {"drive", "Drive", Unit::Decibel, Taper::Linear, 0.0f, 36.0f, 12.0f, 20.0f, true, false, false, "%.1f dB", nullptr, 0},
    {"shape", "Shape", Unit::Choice, Taper::Stepped, 0.0f, 2.0f, 0.0f, 0.0f, false, false, true, "%.0f", kShapes, 3},
    {"mode", "Mode", Unit::Choice, Taper::Stepped, 0.0f, 1.0f, 0.0f, 0.0f, false, false, true, "%.0f", kModes, 2},
    {"focus", "Focus", Unit::Hertz, Taper::Log, 500.0f, 8000.0f, 3000.0f, 20.0f, true, false, false, "%.0f Hz", nullptr, 0},
    {"tone", "Tone", Unit::Decibel, Taper::Linear, -12.0f, 12.0f, 0.0f, 20.0f, true, false, false, "%+.1f dB", nullptr, 0},
    {"mix", "Mix", Unit::Percent, Taper::Linear, 0.0f, 100.0f, 100.0f, 20.0f, true, false, false, "%.0f %%", nullptr, 0},
    {"output", "Output", Unit::Decibel, Taper::Linear, -24.0f, 12.0f, 0.0f, 20.0f, true, false, false, "%.1f dB", nullptr, 0},
    {"quality", "Quality", Unit::Choice, Taper::Stepped, 0.0f, 3.0f, 3.0f, 0.0f, false, true, false, "%.0f", kQualities, 4},
    // Switching it moves the level by what drive took: declicked by the base.
    {"level_match", "Level match", Unit::Toggle, Taper::Stepped, 0.0f, 1.0f, 0.0f, 0.0f, true, false, true, "%.0f", kOffOn, 2},
};

const Descriptor kDesc = {"org.sonora.saturator", "AS Saturator", "Distortion", 1, kParams, kParamCount, 1, 2, false};

// 10^(kExciterAimDb / 20): db_to_gain is not constexpr.
const double kAim = dsp::db_to_gain(kExciterAimDb);

// A first-order high-pass at the oversampled rate with its pole at
// exp(-2 pi fc / fs): y[n] = x[n] - x[n-1] + r y[n-1].
struct DcBlocker {
    double r = 0.999, x1 = 0.0, y1 = 0.0;
    double tick(double x) noexcept SONORA_RT {
        const double y = x - x1 + r * y1;
        x1 = x;
        y1 = y;
        return y;
    }
    void reset() noexcept { x1 = y1 = 0.0; }
};

// One-pole low-pass, y += (1 - p)(x - y), pole p = exp(-2 pi f / fs).
struct OnePole {
    double y = 0.0;
    double tick(double p, double x) noexcept SONORA_RT {
        y = (1.0 - p) * x + p * y;
        return y;
    }
    void reset() noexcept { y = 0.0; }
};

// What the editor draws (ui_hints.h): the input and output levels (the live
// dot on the transfer curve), the static transfer curve and the harmonics
// bars; the host's control thread writes both from the ResponseModel
// (ADR-0272), never process().
const MeterDecl kMeters[] = {kInputMeter, kOutputMeter};
const CurveDecl kCurves[] = {
    {"transfer", "Transfer curve", "dB", "dB", 128, false, -60.0f, 0.0f, -60.0f, 6.0f},
    {"harmonics", "Harmonics 2 to 8", "harmonic", "dB", 7, false, 2.0f, 8.0f, -90.0f, 0.0f},
};
const ParamHint kHints[] = {
    {"drive", "Curve", Widget::Knob, "transfer"},
    {"shape", "Curve", Widget::Choice, "transfer"},
    {"mode", "Curve", Widget::Choice, nullptr},
    {"focus", "Curve", Widget::Knob, nullptr},
    {"tone", "Output", Widget::Knob, nullptr},
    {"mix", "Output", Widget::Knob, "transfer"},
    {"output", "Output", Widget::Knob, nullptr},
    {"quality", "Output", Widget::Choice, nullptr},
    {"level_match", "Output", Widget::Switch, nullptr},
};
const UiHints kUi = {kHints, sizeof kHints / sizeof kHints[0], kMeters, 2, kCurves, 2};

class Saturator final : public ProcessorBase {
public:
    Saturator() : ProcessorBase(kDesc) { publish_levels(0, 1); }
    const UiHints* ui_hints() const noexcept override { return &kUi; }
    const ResponseModel* response() const noexcept override { return saturator_response(); }

protected:
    bool on_prepare() override {
        long q = std::lround(value(kQuality));
        q = q < 0 ? 0 : (q > 3 ? 3 : q);
        factor_ = kFactors[q];
        const double passband = std::fmin(0.4535, 20000.0 / sample_rate());
        if (!os_.prepare(factor_, channels(), max_frames(), passband)) return false;
        latency_ = os_.latency();
        set_latency(latency_);
        for (auto& l : dry_) l.prepare(latency_);
        for (auto& l : highs_) l.prepare(latency_);
        match_.prepare(sample_rate(), kMatchMinDb, kMatchMaxDb, dsp::LevelMatch::Peaks::Duck);
        project_ = dsp::time_constant_coeff(kProjectSeconds, sample_rate());
        for (auto& d : dc_) d.r = std::exp(-dsp::kTwoPi * kDcHz / (sample_rate() * factor_));
        tone_pole_ = std::exp(-dsp::kTwoPi * kToneHz / sample_rate());
        scaled_.assign(max_frames(), 0.0f);
        for (auto& w : wet_) w.assign(max_frames(), 0.0f);
        for (auto* v : {&drive_, &inv_drive_, &tone_, &mix_, &post_, &pole_, &highs_at_[0], &highs_at_[1]}) v->assign(max_frames(), 0.0);
        return true;
    }

    void on_reset() noexcept override {
        os_.reset();
        for (auto& l : dry_) l.reset();
        for (auto& l : highs_) l.reset();
        reset_match();
        for (auto& d : dc_) d.reset();
        for (auto& c : split_) {
            for (auto& f : c) f.reset();
        }
        for (auto& f : tone_lp_) f.reset();
    }

    void render(const float* const* in, float* const* out, const float* const*, std::uint32_t,
                std::uint32_t frames) noexcept override {
        const long sh = std::lround(value(kShape));
        const bool exciter = value(kMode) >= 0.5f;
        // A parameter that is not moving gives the same value every sample:
        // its gain once per block, the same bits as once per sample.
        auto gains = [frames](ParamSmoother& sm, double* dst, auto&& f) noexcept {
            if (sm.moving()) {
                for (std::uint32_t k = 0; k < frames; ++k) dst[k] = f(sm.next());
            } else {
                const double g = f(sm.next());
                for (std::uint32_t k = 0; k < frames; ++k) dst[k] = g;
            }
        };
        const double fs = sample_rate();
        gains(smoother(kDrive), drive_.data(), [](double v) noexcept { return dsp::db_to_gain(v); });
        for (std::uint32_t k = 0; k < frames; ++k) inv_drive_[k] = 1.0 / drive_[k];
        gains(smoother(kTone), tone_.data(), [](double v) noexcept { return dsp::db_to_gain(v); });
        gains(smoother(kMix), mix_.data(), [](double v) noexcept { return 0.01 * v; });
        gains(smoother(kOutput), post_.data(), [](double v) noexcept { return dsp::db_to_gain(v); });
        gains(smoother(kFocus), pole_.data(), [fs](double hz) noexcept { return std::exp(-dsp::kTwoPi * hz / fs); });

        const std::uint32_t chs = channels();
        const std::uint32_t n = frames * factor_;
        const bool match = value(kLevelMatch) >= 0.5f;
        // What was measured in another mode is of another signal.
        if (exciter != was_exciter_) reset_match();
        was_exciter_ = exciter;
        for (std::uint32_t c = 0; c < chs; ++c) {
            // Ahead of the curve: the whole signal, or its high part (two
            // one-pole high-passes in cascade).
            for (std::uint32_t k = 0; k < frames; ++k) {
                double s = in[c][k];
                if (exciter) {
                    const double h1 = s - split_[c][0].tick(pole_[k], s);
                    s = h1 - split_[c][1].tick(pole_[k], h1);
                }
                highs_[c].push(static_cast<float>(s));
                highs_at_[c][k] = highs_[c].read(latency_);
                scaled_[k] = static_cast<float>(s * drive_[k]);
            }
            double* x = os_.up(c, scaled_.data(), frames);
            switch (sh) {
                case 1: shape<Warm>(x, n, exciter, c); break;
                case 2: shape<Hard>(x, n, exciter, c); break;
                default: shape<Soft>(x, n, exciter, c); break;
            }
            os_.down(c, wet_[c].data(), frames);
        }
        for (std::uint32_t k = 0; k < frames; ++k) {
            double d[kMaxCh] = {}, w[kMaxCh] = {};
            for (std::uint32_t c = 0; c < chs; ++c) {
                dry_[c].push(in[c][k]);
                d[c] = dry_[c].read(latency_);
                w[c] = wet_[c][k] * inv_drive_[k];
            }
            // Measured with the switch off too: a gain that starts from nothing
            // when it is turned on is a click, at a zero crossing above all.
            double unheard[kMaxCh] = {w[0], w[1]};
            level(d, match ? w : unheard, k, chs, exciter);
            for (std::uint32_t c = 0; c < chs; ++c) {
                // Tone: the part above the corner scaled, the rest left.
                const double lo = tone_lp_[c].tick(tone_pole_, w[c]);
                const double toned = lo + tone_[k] * (w[c] - lo);
                const double y = exciter ? d[c] + mix_[k] * toned : d[c] + mix_[k] * (toned - d[c]);
                out[c][k] = static_cast<float>(y * post_[k]);
            }
        }
    }

private:
    static constexpr std::uint32_t kMaxCh = 2;
    // The exciter's residue is far under the highs at a low drive: it may need
    // this much to be heard. Saturate mode never asks for more than its drive.
    static constexpr double kMatchMinDb = -40.0, kMatchMaxDb = 48.0;
    static constexpr double kProjectSeconds = 0.3;

    void reset_match() noexcept SONORA_RT {
        match_.reset();
        for (std::uint32_t c = 0; c < kMaxCh; ++c) hh_[c] = hw_[c] = 0.0;
    }

    // Level match, one sample of every channel in place: one gain for both, so
    // the image stays. Saturate mode: the wet signal at the level of the dry.
    void level(const double* d, double* w, std::uint32_t k, std::uint32_t chs, bool exciter) noexcept SONORA_RT {
        double before = 0.0, after = 0.0, before_peak = 0.0, after_peak = 0.0;
        // Each stage of the split passes 2p / (1 + p) of the very top, not all of
        // it: 1.9 dB short at 3 kHz, 5.7 at 8 kHz. Set against the highs as they
        // come out, the harmonics would be that much too quiet.
        const double p = pole_[k];
        const double whole = exciter ? (1.0 + p) * (1.0 + p) / (4.0 * p * p) : 1.0;
        const double aim = exciter ? whole * kAim * std::sqrt(drive_[k]) : 1.0;
        for (std::uint32_t c = 0; c < chs; ++c) {
            double ref = d[c], bound = d[c];
            if (exciter) {
                // The curve's difference holds the highs themselves, compressed
                // and so of opposite sign: raised as it stands it would eat them.
                // Its projection on them is taken out, what is left is new.
                const double h = highs_at_[c][k];
                if (dsp::is_finite(w[c])) {
                    hh_[c] = project_ * hh_[c] + (1.0 - project_) * h * h;
                    hw_[c] = project_ * hw_[c] + (1.0 - project_) * h * w[c];
                }
                if (hh_[c] > 1e-12) w[c] -= hw_[c] / hh_[c] * h;
                else hh_[c] = hw_[c] = 0.0;  // never decays into denormals
                ref = aim * h;
                // Harmonics have taller peaks than the tone they come from, so
                // the aim's own peak would hold them 4 dB under it: what they
                // must not pass is the highs.
                bound = whole * h;
            }
            before += ref * ref;
            after += w[c] * w[c];
            before_peak = std::fmax(before_peak, std::fabs(bound));
            after_peak = std::fmax(after_peak, std::fabs(w[c]));
        }
        const double g = match_.add(before, after, before_peak, after_peak);
        for (std::uint32_t c = 0; c < chs; ++c) w[c] *= g;
    }

    // Saturate mode keeps f(u); exciter mode keeps what the curve added to
    // the split part, f(u) - u, which is added to the dry signal.
    template <class Curve>
    void shape(double* x, std::uint32_t n, bool exciter, std::uint32_t c) noexcept SONORA_RT {
        DcBlocker& dc = dc_[c];
        if (exciter) {
            for (std::uint32_t i = 0; i < n; ++i) x[i] = dc.tick(Curve::f(x[i]) - x[i]);
        } else {
            for (std::uint32_t i = 0; i < n; ++i) x[i] = dc.tick(Curve::f(x[i]));
        }
    }

    dsp::Oversampler os_;
    dsp::DelayLine dry_[2];
    DcBlocker dc_[2];
    OnePole split_[2][2];
    OnePole tone_lp_[2];
    std::uint32_t factor_ = 4, latency_ = 0;
    double tone_pole_ = 0.0;
    std::vector<float> scaled_, wet_[kMaxCh];
    dsp::LevelMatch match_;
    dsp::DelayLine highs_[kMaxCh];             // what went into the curve, latency-matched
    std::vector<double> highs_at_[kMaxCh];     // the same over the block
    double hh_[kMaxCh] = {0.0, 0.0}, hw_[kMaxCh] = {0.0, 0.0};
    double project_ = 0.0;
    bool was_exciter_ = false;
    std::vector<double> drive_, inv_drive_, tone_, mix_, post_, pole_;
};

}  // namespace

std::unique_ptr<Processor> make_saturator() { return std::make_unique<Saturator>(); }

}  // namespace sonora::native
