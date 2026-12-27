// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/native/transient.h"

#include <cmath>

#include "sonora/dsp/dynamics.h"
#include "sonora/dsp/level_match.h"
#include "sonora/dsp/math.h"
#include "sonora/native/processor_base.h"

namespace sonora::native {

namespace {

using namespace transient;

const char* const kOffOn[] = {"off", "on"};

const ParamInfo kParams[kParamCount] = {
    kBypassParam,
    {"attack", "Attack", Unit::Decibel, Taper::Linear, -15.0f, 15.0f, 0.0f, 20.0f, true, false, false, "%+.1f dB", nullptr, 0},
    {"sustain", "Sustain", Unit::Decibel, Taper::Linear, -15.0f, 15.0f, 0.0f, 20.0f, true, false, false, "%+.1f dB", nullptr, 0},
    {"speed", "Speed", Unit::Ratio, Taper::Log, 0.25f, 4.0f, 1.0f, 20.0f, true, false, false, "%.2fx", nullptr, 0},
    {"link", "Stereo link", Unit::Percent, Taper::Linear, 0.0f, 100.0f, 100.0f, 20.0f, true, false, false, "%.0f %%", nullptr, 0},
    {"gain", "Output gain", Unit::Decibel, Taper::Linear, -12.0f, 12.0f, 0.0f, 20.0f, true, false, false, "%+.1f dB", nullptr, 0},
    {"level_match", "Level match", Unit::Toggle, Taper::Stepped, 0.0f, 1.0f, 0.0f, 0.0f, true, false, true, "%.0f", kOffOn, 2},
};

const Descriptor kDesc = {"org.sonora.transient", "AS Transient", "Dynamics", 1, kParams, kParamCount, 1, 2, false};

// What an editor draws (ui_hints.h): the levels, so a hit pushed over full scale
// is seen, and the sections.
const MeterDecl kMeters[] = {kInputMeter, kOutputMeter};
const ParamHint kHints[] = {
    {"attack", "Shape", Widget::Knob, nullptr},
    {"sustain", "Shape", Widget::Knob, nullptr},
    {"speed", "Detector", Widget::Knob, nullptr},
    {"link", "Detector", Widget::Knob, nullptr},
    {"gain", "Output", Widget::Knob, nullptr},
    {"level_match", "Output", Widget::Switch, nullptr},
};
const UiHints kUi = {kHints, sizeof kHints / sizeof kHints[0], kMeters, 2, nullptr, 0};

constexpr std::uint32_t kControl = 16;
constexpr std::uint32_t kMaxCh = 2;
// Time constants at speed 1 x, seconds. The fast follower finds the onset
// within about a millisecond; its release is long enough that a 100 Hz
// tone's half-wave ripple stays inside the dead zone. The slow follower
// sets how long "attack" lasts (tens of ms) and how fast a decay must be
// to count as sustain.
constexpr double kFastAttack = 0.0005, kFastRelease = 0.020;
constexpr double kSlowAttack = 0.030, kSlowRelease = 0.120;
constexpr double kGainSmooth = 0.002;
constexpr double kDeadZoneDb = 2.0;   // |ratio| below which nothing is applied
constexpr double kFullDb = 6.0;       // ... and the width over which the weight reaches 1
constexpr double kFloorDb = -66.0;    // below this slow level, weights fade out
constexpr double kFloorFadeDb = 6.0;  // so the noise floor of a silent take is not pumped

class Transient final : public ProcessorBase {
public:
    Transient() : ProcessorBase(kDesc) { publish_levels(0, 1); }
    const UiHints* ui_hints() const noexcept override { return &kUi; }

protected:
    bool on_prepare() override {
        gs_ = dsp::time_constant_coeff(kGainSmooth, sample_rate());
        match_.prepare(sample_rate(), kMatchMinDb, kMatchMaxDb);
        peak_hold_ = dsp::time_constant_coeff(kPeakHold, sample_rate());
        update_times();
        return true;
    }
    void on_reset() noexcept override {
        for (std::uint32_t c = 0; c < kMaxCh; ++c) {
            fast_[c].reset();
            slow_[c].reset();
            g_[c] = 0.0;
        }
        reset_match();
    }
    void on_param(std::uint32_t index, bool jump) noexcept override {
        if (jump && index == kSpeed) update_times();
    }

    void render(const float* const* in, float* const* out, const float* const*, std::uint32_t,
                std::uint32_t frames) noexcept override {
        const std::uint32_t chs = channels();
        const bool match = value(kLevelMatch) >= 0.5f;
        if (match != matching_) reset_match();
        matching_ = match;
        for (std::uint32_t pos = 0; pos < frames; pos += kControl) {
            const std::uint32_t m = frames - pos < kControl ? frames - pos : kControl;
            if (smoother(kSpeed).moving()) {
                smoother(kSpeed).advance(m);
                update_times();
            }
            for (std::uint32_t i = 0; i < m; ++i) {
                const std::uint32_t k = pos + i;
                const double a_db = smoother(kAttack).next();
                const double s_db = smoother(kSustain).next();
                const double link = smoother(kLink).next() * 0.01;
                const double out_g = dsp::db_to_gain(smoother(kGain).next());
                double peak = 0.0;
                double wet[kMaxCh] = {0.0, 0.0};
                double before = 0.0, after = 0.0, after_peak = 0.0;
                for (std::uint32_t c = 0; c < chs; ++c) peak = std::fmax(peak, std::fabs(static_cast<double>(in[c][k])));
                for (std::uint32_t c = 0; c < chs; ++c) {
                    const double x = in[c][k];
                    const double det = link * peak + (1.0 - link) * std::fabs(x);
                    const double f = fast_[c].process(det);
                    const double sl = slow_[c].process(det);
                    const double f_db = dsp::gain_to_db(f, -200.0);
                    const double s_lvl = dsp::gain_to_db(sl, -200.0);
                    const double diff = f_db - s_lvl;
                    double wa = (diff - kDeadZoneDb) / kFullDb;
                    double ws = (-diff - kDeadZoneDb) / kFullDb;
                    wa = wa < 0.0 ? 0.0 : (wa > 1.0 ? 1.0 : wa);
                    ws = ws < 0.0 ? 0.0 : (ws > 1.0 ? 1.0 : ws);
                    // A silent take has no transients: fade the shaping out
                    // under the floor rather than lift the noise.
                    double fl = (f_db - kFloorDb) / kFloorFadeDb;
                    fl = fl < 0.0 ? 0.0 : (fl > 1.0 ? 1.0 : fl);
                    const double target = fl * (a_db * wa + s_db * ws);
                    g_[c] = gs_ * g_[c] + (1.0 - gs_) * target;
                    if (match) yield_tail(c, std::fabs(x), fl * s_db * ws);
                    wet[c] = x * dsp::db_to_gain(g_[c]);
                    before += x * x;
                    after += wet[c] * wet[c];
                    after_peak = std::fmax(after_peak, std::fabs(wet[c]));
                }
                const double level = match ? match_.add(before, after, peak, after_peak) : 1.0;
                for (std::uint32_t c = 0; c < chs; ++c) out[c][k] = static_cast<float>(wet[c] * level * out_g);
            }
        }
    }

private:
    void reset_match() noexcept SONORA_RT {
        match_.reset();
        for (std::uint32_t c = 0; c < kMaxCh; ++c) tail_[c] = recent_[c] = 0.0;
    }
    // The lift of a tail gets out of the way of the next hit: what is left of it
    // when a hit arrives (the gain takes 2 ms to move) put a spike of up to the
    // whole boost on the hit's first millisecond, and the level match then turned
    // the track down by it, 2.5 to 9 dB at +6 and +12 of sustain (computed on a
    // 60 Hz hit). Only the tail's own part of the gain is given up, and only as far
    // as the input's recent peak asks; an attack boost is never cut here.
    void yield_tail(std::uint32_t c, double a, double tail_db) noexcept SONORA_RT {
        recent_[c] = std::fmax(a, peak_hold_ * recent_[c]);
        tail_[c] = gs_ * tail_[c] + (1.0 - gs_) * tail_db;
        if (tail_[c] < 1e-6) return;  // no lift: nothing to give, and no logarithm
        const double over = g_[c] - (dsp::gain_to_db(recent_[c], -200.0) - dsp::gain_to_db(a, -400.0));
        if (over <= 0.0) return;
        const double cut = std::fmin(over, tail_[c]);
        g_[c] -= cut;
        tail_[c] -= cut;
    }
    void update_times() noexcept {
        const double sp = smoother(kSpeed).current();
        for (auto& f : fast_) f.set_times(kFastAttack / sp, kFastRelease / sp, sample_rate());
        for (auto& s : slow_) s.set_times(kSlowAttack / sp, kSlowRelease / sp, sample_rate());
    }

    dsp::BranchingSmoother fast_[kMaxCh], slow_[kMaxCh];
    // Both controls at the end of their range, with some room.
    static constexpr double kMatchMinDb = -24.0, kMatchMaxDb = 24.0;
    dsp::LevelMatch match_;
    bool matching_ = false;
    static constexpr double kPeakHold = 2.0;  // as level_match.h holds its peaks
    double peak_hold_ = 0.0;
    double tail_[kMaxCh] = {0.0, 0.0}, recent_[kMaxCh] = {0.0, 0.0};
    double g_[kMaxCh] = {0.0, 0.0};
    double gs_ = 0.0;
};

}  // namespace

std::unique_ptr<Processor> make_transient() { return std::make_unique<Transient>(); }

}  // namespace sonora::native
