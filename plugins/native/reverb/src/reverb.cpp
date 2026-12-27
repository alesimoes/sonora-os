// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/native/reverb.h"

#include <cmath>
#include <vector>

#include "sonora/dsp/biquad.h"
#include "sonora/dsp/delay_line.h"
#include "sonora/dsp/fdn.h"
#include "sonora/dsp/math.h"
#include "sonora/dsp/smoothing.h"
#include "sonora/native/mix_law.h"
#include "sonora/native/processor_base.h"
#include "space_stage.h"

namespace sonora::native {

namespace {

using namespace reverb;

const char* const kOffOn[] = {"off", "on"};
const char* const kPatterns[kEarlyPatternCount] = {"fixed", "follows size"};
const char* const kSpaces[] = {"classic", "plate", "chamber", "room", "hall"};

const ParamInfo kParams[kParamCount] = {
    kBypassParam,
    // Pre-delay and size are not ramped: a change crossfades taps (reverb.h).
    {"predelay", "Pre-delay", Unit::Milliseconds, Taper::Linear, 0.0f, static_cast<float>(kMaxPredelayMs), 10.0f, 0.0f, true, false, false, "%.1f ms", nullptr, 0},
    {"decay", "Decay", Unit::Seconds, Taper::Log, 0.2f, 20.0f, 2.0f, 50.0f, true, false, false, "%.2f s", nullptr, 0},
    {"size", "Size", Unit::Percent, Taper::Linear, 0.0f, 100.0f, 70.0f, 0.0f, true, false, false, "%.0f %%", nullptr, 0},
    {"diffusion", "Diffusion", Unit::Percent, Taper::Linear, 0.0f, 100.0f, 70.0f, 20.0f, true, false, false, "%.0f %%", nullptr, 0},
    {"low_ratio", "Low decay", Unit::None, Taper::Log, 0.5f, 2.0f, 1.0f, 50.0f, true, false, false, "%.2f x", nullptr, 0},
    {"low_freq", "Low crossover", Unit::Hertz, Taper::Log, 50.0f, 1000.0f, 250.0f, 50.0f, true, false, false, "%.0f Hz", nullptr, 0},
    {"high_ratio", "High decay", Unit::None, Taper::Log, 0.1f, 1.0f, 0.5f, 50.0f, true, false, false, "%.2f x", nullptr, 0},
    {"high_freq", "High crossover", Unit::Hertz, Taper::Log, 1000.0f, 16000.0f, 5000.0f, 50.0f, true, false, false, "%.0f Hz", nullptr, 0},
    {"low_cut", "Low cut", Unit::Hertz, Taper::Log, 20.0f, 1000.0f, 20.0f, 20.0f, true, false, false, "%.0f Hz", nullptr, 0},
    {"high_cut", "High cut", Unit::Hertz, Taper::Log, 1000.0f, 20000.0f, 20000.0f, 20.0f, true, false, false, "%.0f Hz", nullptr, 0},
    {"width", "Width", Unit::Percent, Taper::Linear, 0.0f, 100.0f, 100.0f, 20.0f, true, false, false, "%.0f %%", nullptr, 0},
    // Ramped inside the processor (50 ms), so a toggle is never a step.
    {"freeze", "Freeze", Unit::Toggle, Taper::Stepped, 0.0f, 1.0f, 0.0f, 0.0f, true, false, false, "%.0f", kOffOn, 2},
    {"mix", "Mix", Unit::Percent, Taper::Linear, 0.0f, 100.0f, 25.0f, 20.0f, true, false, false, "%.0f %%", nullptr, 0},
    // Appended, never inserted: a session saved before it has no value for
    // it and takes the default, the spread stage fully in (reverb.h).
    {"spread", "Spread", Unit::Percent, Taper::Linear, 0.0f, 100.0f, 100.0f, 20.0f, true, false, false, "%.0f %%", nullptr, 0},
    // Both defaults are the sound before the parameters existed (reverb.h).
    {"early", "Early reflections", Unit::Percent, Taper::Linear, 0.0f, 100.0f, 100.0f, 20.0f, true, false, false, "%.0f %%", nullptr, 0},
    // Not automatable: a choice of algorithm, faded when changed by hand.
    {"early_pattern", "Early pattern", Unit::Choice, Taper::Stepped, 0.0f, 1.0f, 0.0f, 0.0f, false, false, false, "%.0f", kPatterns, kEarlyPatternCount, 0.0f},
    // Classic is the port's default too, not only absent_value: a session
    // keeps an insert's values as port keys, and a key it lacks is the
    // default (ADR-0356 section 11). A new insert is given Chamber by the
    // interface (ui/qt/src/new_insert_params.h).
    {"space", "Space", Unit::Choice, Taper::Stepped, 0.0f, 4.0f, 0.0f, 0.0f, false, false, true, "%.0f", kSpaces, 5, 0.0f},
    // Not heard in Classic, whose lines stand still.
    {"motion", "Motion", Unit::Percent, Taper::Linear, 0.0f, 100.0f, 30.0f, 50.0f, true, false, false, "%.0f %%", nullptr, 0},
};

const Descriptor kDesc = {"org.sonora.reverb", "AS Reverb", "Reverb", 1, kParams, kParamCount, 1, 2, false};

// Coefficients (decay filters, wet filters) and taps are updated every
// kControl samples, counted across render() calls, so the output does not
// depend on how a host splits its blocks.
constexpr std::uint32_t kControl = 32;
constexpr double kFadeSeconds = 0.030;
constexpr double kFreezeSeconds = 0.050;
constexpr std::uint32_t kSizeSteps = 101;  // size in whole percent
constexpr std::uint32_t kAllpasses = 4;
// The diffusers' delays, in ms, a little apart between the channels so the
// two inputs are smeared differently. Ratios near the golden mean keep
// their echoes from lining up.
constexpr double kDiffuserMs[2][kAllpasses] = {{1.31, 2.17, 3.53, 5.71}, {1.43, 2.29, 3.67, 5.89}};

// The spread stage (reverb.h). The network's two outputs are the same 16
// line signals at the same instants, recombined with +-1 (fdn.cpp), so an
// echo differs between left and right in polarity only, never in time.
// Two allpasses per output, of different lengths on each side, turn that
// into a time difference of several ms (the decorrelators of Schroeder's
// allpass kind; Kendall, "The decorrelation of audio signals and its
// impact on spatial imagery", CMJ 19(4), 1995). An allpass keeps the
// magnitude spectrum, so neither the decay nor the frozen level moves.
constexpr std::uint32_t kSpreadAllpasses = 2;
constexpr double kSpreadMs[2][kSpreadAllpasses] = {{6.13, 10.37}, {7.61, 12.49}};
constexpr double kSpreadG = 0.5;

// Early reflections, read from the pre-delay lines ("fixed"). Each output takes four
// from its own input and three, later and softer, from the other input
// (the far wall), at times that differ between the sides: a source on the
// left is answered first and loudest on the left, and a centred one gets
// two different patterns. The gains sit near the level of the network's
// own first echoes (1/16 each) and alternate in sign, so the stage adds
// little below 100 Hz and its energy (0.05 of a unit impulse's, against
// about 0.1 for the tail at the shortest measured decay) stays under the
// tail in the T30 measurement. All of it ends before 35 ms, ahead of the
// tail-correlation window. Not derived from a measured room.
//
// "follows size" reads the same table from the diffusers' outputs, with the
// times scaled as the network's lines are (1 at the default size). The fixed
// pattern puts one comb on every source at every size, and at small sizes
// lasts longer than the room; a diffused cluster is what a classic digital
// hall uses for that reason. An allpass after the sum would not do: it
// leaves the comb's magnitude as it is.
struct EarlyTap {
    double ms, gain;
};
constexpr std::uint32_t kEarlySame = 4;
constexpr std::uint32_t kEarlyCross = 3;
constexpr double kEarlyMaxMs = 34.0;
constexpr EarlyTap kEarlySameTaps[2][kEarlySame] = {
    {{4.3, 0.140}, {9.7, -0.112}, {16.1, 0.091}, {23.9, -0.070}},
    {{5.3, 0.140}, {11.3, -0.112}, {17.9, 0.091}, {26.3, -0.070}}};
constexpr EarlyTap kEarlyCrossTaps[2][kEarlyCross] = {
    {{13.1, 0.055}, {21.1, -0.045}, {30.7, 0.035}},
    {{14.3, 0.055}, {22.7, -0.045}, {33.1, 0.035}}};

constexpr double kEarlyDefaultSize = 0.70;
double size_scale(double size) noexcept { return dsp::Fdn::kMinScale + (1.0 - dsp::Fdn::kMinScale) * size; }

// A pre-delay tap and, while a change is under way, the one it crossfades
// from (as the delay's taps do). Read after the push: read(0) is this
// sample, so a pre-delay of 0 is direct.
struct Tap {
    std::uint32_t cur = 0, old = 0;
    std::uint32_t fade = 0;  // samples into the fade; == len when idle
    double read(const dsp::DelayLine& d, std::uint32_t len) const noexcept { return read_at(d, len, 0); }
    // The same tap `behind` samples later: an early reflection follows the
    // pre-delay, through its crossfade too.
    double read_at(const dsp::DelayLine& d, std::uint32_t len, std::uint32_t behind) const noexcept {
        if (fade >= len) return d.read(cur + behind);
        const double w = 0.5 - 0.5 * std::cos(dsp::kPi * (static_cast<double>(fade) / len));
        return (1.0 - w) * d.read(old + behind) + w * d.read(cur + behind);
    }
};

// What the editor draws (ui_hints.h): the decay of the tail over time, left
// and right, which the host's control thread writes from the ResponseModel
// (ADR-0272), never process().
const CurveDecl kCurves[] = {
    {"decay", "Decay, left", "s", "dB", 128, false, 0.0f, kDecaySeconds, kDecayFloorDb, 0.0f},
    {"decay_r", "Decay, right", "s", "dB", 128, false, 0.0f, kDecaySeconds, kDecayFloorDb, 0.0f},
};
const ParamHint kHints[] = {
    {"predelay", "Space", Widget::Knob, "decay"},
    {"decay", "Space", Widget::Knob, "decay"},
    {"size", "Space", Widget::Knob, nullptr},
    {"diffusion", "Space", Widget::Knob, nullptr},
    {"low_ratio", "Colour", Widget::Knob, "decay"},
    {"low_freq", "Colour", Widget::Knob, "decay"},
    {"high_ratio", "Colour", Widget::Knob, "decay"},
    {"high_freq", "Colour", Widget::Knob, "decay"},
    {"low_cut", "Output", Widget::Knob, nullptr},
    {"high_cut", "Output", Widget::Knob, nullptr},
    {"width", "Output", Widget::Knob, nullptr},
    {"freeze", "Space", Widget::Switch, "decay"},
    {"mix", "Output", Widget::Knob, nullptr},
    {"spread", "Output", Widget::Knob, nullptr},
    {"early", "Space", Widget::Knob, nullptr},
    {"early_pattern", "Space", Widget::Switch, nullptr},
    {"space", "Space", Widget::Choice, nullptr},
    {"motion", "Space", Widget::Knob, nullptr},
};
const MeterDecl kMeters[] = {kInputMeter, kOutputMeter};
const UiHints kUi = {kHints, sizeof kHints / sizeof kHints[0], kMeters, 2, kCurves, 2};

class Reverb final : public ProcessorBase {
public:
    Reverb() : ProcessorBase(kDesc) { publish_levels(0, 1); }
    const UiHints* ui_hints() const noexcept override { return &kUi; }
    const ResponseModel* response() const noexcept override { return reverb_response(); }

protected:
    bool on_prepare() override {
        const double fs = sample_rate();
        table_.assign(static_cast<std::size_t>(kSizeSteps) * dsp::Fdn::kLines, 0u);
        std::uint32_t longest = 1;
        for (std::uint32_t s = 0; s < kSizeSteps; ++s) {
            std::uint32_t* m = &table_[static_cast<std::size_t>(s) * dsp::Fdn::kLines];
            dsp::Fdn::lengths_for(s / 100.0, fs, m);
            for (std::uint32_t i = 0; i < dsp::Fdn::kLines; ++i) longest = m[i] > longest ? m[i] : longest;
        }
        fdn_.prepare(fs, longest, channels() == 2);
        // The early reflections read behind the pre-delay tap.
        const auto pre = static_cast<std::uint32_t>(std::ceil(kMaxPredelayMs * 1e-3 * fs)) + 1 +
                         static_cast<std::uint32_t>(std::ceil(kEarlyMaxMs * 1e-3 * fs)) + 1;
        const double longest_early = kEarlyMaxMs * size_scale(1.0) / size_scale(kEarlyDefaultSize);
        for (int c = 0; c < 2; ++c) {
            pre_[c].prepare(pre);
            diffused_[c].prepare(static_cast<std::uint32_t>(std::ceil(longest_early * 1e-3 * fs)) + 1);
            for (std::uint32_t a = 0; a < kAllpasses; ++a) {
                ap_[c][a].prepare(static_cast<std::uint32_t>(std::lround(kDiffuserMs[c][a] * 1e-3 * fs)));
            }
            for (std::uint32_t a = 0; a < kSpreadAllpasses; ++a) {
                spread_[c][a].prepare(static_cast<std::uint32_t>(std::lround(kSpreadMs[c][a] * 1e-3 * fs)));
            }
            for (std::uint32_t k = 0; k < kEarlySame; ++k) early_same_[c][k] = early_samples(kEarlySameTaps[c][k].ms, fs);
            for (std::uint32_t k = 0; k < kEarlyCross; ++k) early_cross_[c][k] = early_samples(kEarlyCrossTaps[c][k].ms, fs);
        }
        spaces_.prepare(fs, static_cast<std::uint32_t>(std::ceil(kMaxPredelayMs * 1e-3 * fs)) + 1, kDiffuserMs);
        fade_len_ = static_cast<std::uint32_t>(std::lround(kFadeSeconds * fs));
        freeze_.set_ramp_samples(static_cast<std::uint32_t>(std::lround(kFreezeSeconds * fs)));
        follow_.set_ramp_samples(fade_len_);
        prepared_ = true;
        return true;
    }

    void on_reset() noexcept override {
        start_space();
        update_filters(0, true);
        freeze_.reset(value(kFreeze) >= 0.5f ? 1.0 : 0.0);
        follow_.reset(value(kEarlyPattern) >= 0.5f ? 1.0 : 0.0);
        ctl_left_ = 0;
    }

    void reset_classic() noexcept {
        fdn_.set_lengths(size_lengths(), 0, true);
        fdn_.set_decay(decay_spec(false), 0);
        fdn_.reset();
        for (int c = 0; c < 2; ++c) {
            pre_[c].reset();
            diffused_[c].reset();
            for (auto& a : ap_[c]) a.reset();
            for (auto& a : spread_[c]) a.reset();
            tap_[c].cur = tap_[c].old = predelay_samples();
            tap_[c].fade = fade_len_;
        }
        jump_cluster();
    }

    // Only the space that is heard runs, so the one switched to starts empty:
    // on_reset(), or the bottom of the declick that a change of space makes.
    // The wet filters too, or the last of the old tail would ring out of them.
    // Clearing Classic's lines there costs one bounded block (Fdn::reset).
    void start_space() noexcept {
        for (int c = 0; c < 2; ++c) {
            hp_[c].reset();
            lp_[c].reset();
        }
        space_ = static_cast<int>(std::lround(value(kSpace)));
        if (space_ == kClassic) reset_classic();
        else spaces_.start(settings(false));
    }

    void on_param(std::uint32_t index, bool jump) noexcept override {
        if (index == kFreeze) {
            const double f = value(kFreeze) >= 0.5f ? 1.0 : 0.0;
            if (jump) freeze_.reset(f);
            else freeze_.set_target(f);
            return;
        }
        if (index == kEarlyPattern) {
            const double f = value(kEarlyPattern) >= 0.5f ? 1.0 : 0.0;
            if (jump) follow_.reset(f);
            else follow_.set_target(f);
            return;
        }
        // Outside playback a value takes effect at once; before prepare()
        // there is nothing to apply it to, and on_reset() will.
        if (!jump || !prepared_) return;
        if (index == kSpace) {
            if (static_cast<int>(std::lround(value(kSpace))) != space_) start_space();
            return;
        }
        if (space_ != kClassic && (index <= kHighFreq || index == kMotion)) {
            spaces_.snap(settings(false));
            return;
        }
        if (index == kSize || index == kDecay || index == kLowRatio || index == kLowFreq ||
            index == kHighRatio || index == kHighFreq) {
            fdn_.set_lengths(size_lengths(), 0, true);
            fdn_.set_decay(decay_spec(false), 0);
            if (index == kSize) jump_cluster();
        } else if (index == kLowCut || index == kHighCut) {
            update_filters(0, true);
        } else if (index == kPredelay) {
            for (auto& t : tap_) {
                t.cur = t.old = predelay_samples();
                t.fade = fade_len_;
            }
        }
    }

    void render(const float* const* in, float* const* out, const float* const*, std::uint32_t,
                std::uint32_t frames) noexcept override {
        const std::uint32_t chs = channels();
        const double g_span = kMaxDiffusion - kMinDiffusion;
        const bool classic = space_ == kClassic;
        for (std::uint32_t k = 0; k < frames; ++k) {
            if (ctl_left_ == 0) {
                control();
                ctl_left_ = kControl;
            }
            --ctl_left_;
            const double g = kMinDiffusion + g_span * 0.01 * smoother(kDiffusion).next();
            const double width = 0.01 * smoother(kWidth).next();
            const double mix = 0.01 * smoother(kMix).next();
            const double spread = 0.01 * smoother(kSpread).next();
            const double early_level = 0.01 * smoother(kEarly).next();
            const double follow = follow_.next();
            const double frz = freeze_.next();
            const dsp::SvfState::Derived& dh = hp_ramp_.next();
            const dsp::SvfState::Derived& dl = lp_ramp_.next();

            double wl, wr;
            if (classic) {
                double x[2] = {0.0, 0.0};
                for (std::uint32_t c = 0; c < chs; ++c) {
                    pre_[c].push(in[c][k]);
                    double v = tap_[c].read(pre_[c], fade_len_);
                    for (auto& a : ap_[c]) v = a.tick(v, g);
                    x[c] = v;
                    diffused_[c].push(static_cast<float>(v));
                }
                fdn_.tick(x[0], x[1], frz, wl, wr);
            } else if (chs == 2) {
                spaces_.tick(in[0][k], in[1][k], g, spread, frz, wl, wr);
            } else {
                // One channel into both halves and their sum out, at the
                // power one side alone has.
                const double x = 0.7071067811865476 * in[0][k];
                spaces_.tick(x, x, g, spread, frz, wl, wr);
                wl = 0.7071067811865476 * (wl + wr);
            }
            if (chs == 2 && classic) {
                // The allpasses run at any spread, so raising it never
                // starts them from a stale state. At 0 % the sums below
                // are the network's outputs to the bit (the golden files).
                double sl = wl, sr = wr;
                for (auto& a : spread_[0]) sl = a.tick(sl, kSpreadG);
                for (auto& a : spread_[1]) sr = a.tick(sr, kSpreadG);
                // Freeze shuts the input, the early reflections with it.
                const double early = spread * (1.0 - frz) * early_level;
                wl += spread * (sl - wl) + early * early_field(0, follow);
                wr += spread * (sr - wr) + early * early_field(1, follow);
            }
            if (chs == 2) {
                const double m = 0.5 * (wl + wr), s = 0.5 * width * (wl - wr);
                wl = m + s;
                wr = m - s;
            }
            for (std::uint32_t c = 0; c < chs; ++c) {
                if (tap_[c].fade < fade_len_) ++tap_[c].fade;
            }
            if (cluster_fade_ < fade_len_) ++cluster_fade_;
            const double wet[2] = {wl, wr};
            for (std::uint32_t c = 0; c < chs; ++c) {
                const double w = lp_[c].tick(dl, hp_[c].tick(dh, wet[c]));
                const double dry = in[c][k];
                out[c][k] = static_cast<float>(classic ? dry + mix * (w - dry) : dry_at_unity(mix) * dry + mix * w);
            }
        }
    }

private:
    static std::uint32_t early_samples(double ms, double fs) noexcept {
        const long n = std::lround(ms * 1e-3 * fs);
        return static_cast<std::uint32_t>(n < 1 ? 1 : n);
    }

    // One output's early reflections: its own input's taps, then the other
    // input's. Stereo only (both pre-delay lines are fed).
    double early_sum(int c) const noexcept {
        double e = 0.0;
        for (std::uint32_t k = 0; k < kEarlySame; ++k) {
            e += kEarlySameTaps[c][k].gain * tap_[c].read_at(pre_[c], fade_len_, early_same_[c][k]);
        }
        for (std::uint32_t k = 0; k < kEarlyCross; ++k) {
            e += kEarlyCrossTaps[c][k].gain * tap_[1 - c].read_at(pre_[1 - c], fade_len_, early_cross_[c][k]);
        }
        return e;
    }

    // The cluster's taps for one size, for both outputs.
    struct Cluster {
        std::uint32_t same[2][kEarlySame] = {};
        std::uint32_t cross[2][kEarlyCross] = {};
    };

    double early_field(int c, double follow) const noexcept {
        if (follow == 0.0) return early_sum(c);
        const double cluster = cluster_sum(c);
        return follow == 1.0 ? cluster : (1.0 - follow) * early_sum(c) + follow * cluster;
    }

    double cluster_at(const Cluster& t, int c) const noexcept {
        double e = 0.0;
        for (std::uint32_t k = 0; k < kEarlySame; ++k) e += kEarlySameTaps[c][k].gain * diffused_[c].read(t.same[c][k]);
        for (std::uint32_t k = 0; k < kEarlyCross; ++k) e += kEarlyCrossTaps[c][k].gain * diffused_[1 - c].read(t.cross[c][k]);
        return e;
    }

    // A size change crossfades the taps, as it does the network's lines.
    double cluster_sum(int c) const noexcept {
        if (cluster_fade_ >= fade_len_) return cluster_at(cluster_, c);
        const double w = 0.5 - 0.5 * std::cos(dsp::kPi * (static_cast<double>(cluster_fade_) / fade_len_));
        return (1.0 - w) * cluster_at(cluster_old_, c) + w * cluster_at(cluster_, c);
    }

    void design_cluster(std::uint32_t size) noexcept {
        const double scale = size_scale(0.01 * static_cast<double>(size)) / size_scale(kEarlyDefaultSize);
        for (int c = 0; c < 2; ++c) {
            for (std::uint32_t k = 0; k < kEarlySame; ++k)
                cluster_.same[c][k] = early_samples(kEarlySameTaps[c][k].ms * scale, sample_rate());
            for (std::uint32_t k = 0; k < kEarlyCross; ++k)
                cluster_.cross[c][k] = early_samples(kEarlyCrossTaps[c][k].ms * scale, sample_rate());
        }
        cluster_size_ = size;
    }

    void jump_cluster() noexcept {
        design_cluster(size_percent());
        cluster_old_ = cluster_;
        cluster_fade_ = fade_len_;
    }

    std::uint32_t size_percent() const noexcept {
        const long s = std::lround(value(kSize));
        return static_cast<std::uint32_t>(s < 0 ? 0 : (s > 100 ? 100 : s));
    }

    // What the spaces run on. advance: as decay_spec().
    SpaceStage::Settings settings(bool advance) noexcept {
        SpaceStage::Settings s;
        s.space = space_;
        s.size_percent = size_percent();
        s.predelay = predelay_samples();
        s.motion = 0.01 * smoother(kMotion).current();
        s.decay = decay_spec(advance);
        return s;
    }

    const std::uint32_t* size_lengths() const noexcept {
        return &table_[static_cast<std::size_t>(size_percent()) * dsp::Fdn::kLines];
    }

    std::uint32_t predelay_samples() const noexcept {
        const long n = std::lround(value(kPredelay) * 1e-3 * sample_rate());
        return static_cast<std::uint32_t>(n < 0 ? 0 : n);
    }

    // advance: move the smoothers kControl samples on (playback); else
    // read where they are.
    dsp::DecaySpec decay_spec(bool advance) noexcept {
        auto at = [&](std::uint32_t i) {
            return advance ? smoother(i).advance(kControl) : smoother(i).current();
        };
        dsp::DecaySpec s;
        s.t60_s = at(kDecay);
        s.low_ratio = at(kLowRatio);
        s.low_hz = at(kLowFreq);
        s.high_ratio = at(kHighRatio);
        s.high_hz = at(kHighFreq);
        return s;
    }

    bool decay_moving() noexcept {
        return smoother(kDecay).moving() || smoother(kLowRatio).moving() || smoother(kLowFreq).moving() ||
               smoother(kHighRatio).moving() || smoother(kHighFreq).moving();
    }

    void control() noexcept {
        smoother(kMotion).advance(kControl);
        if (smoother(kLowCut).moving() || smoother(kHighCut).moving()) update_filters(kControl, false);
        const bool frozen = freeze_.current() != 0.0 || freeze_.target() != 0.0;
        const bool moving = decay_moving();
        if (space_ == kClassic) control_classic(moving, frozen);
        else spaces_.control(settings(moving), moving, frozen, kControl, fade_len_);
    }

    void control_classic(bool moving, bool frozen) noexcept {
        // Size: a crossfade to the new lengths, started only from rest; a
        // fast sweep becomes a chain of clean 30 ms crossfades.
        // Held while freeze is on or on its way: nothing absorbs then, so a
        // longer tap re-reading history and a shorter one dropping some
        // would move the held energy, and sweeps ratchet it (measured at
        // the network, -11 to +3.5 dB over 50 round trips, test_fdn.cpp).
        // The new size applies once freeze is fully off.
        bool redesign = false;
        if (!fdn_.fading() && !frozen) {
            const std::uint32_t* want = size_lengths();
            const std::uint32_t* have = fdn_.lengths();
            bool differ = false;
            for (std::uint32_t i = 0; i < dsp::Fdn::kLines; ++i) differ |= want[i] != have[i];
            if (differ) {
                fdn_.set_lengths(want, fade_len_, false);
                redesign = true;  // absorption follows each line's length
            }
        }
        if (cluster_size_ != size_percent() && cluster_fade_ >= fade_len_) {
            cluster_old_ = cluster_;
            design_cluster(size_percent());
            cluster_fade_ = 0;
        }
        const std::uint32_t want_pre = predelay_samples();
        for (auto& t : tap_) {
            if (want_pre != t.cur && t.fade >= fade_len_) {
                t.old = t.cur;
                t.cur = want_pre;
                t.fade = 0;
            }
        }
        if (moving || redesign) fdn_.set_decay(decay_spec(true), kControl);
    }

    void update_filters(std::uint32_t m, bool jump) noexcept {
        const double fh = jump ? smoother(kLowCut).current() : smoother(kLowCut).advance(m);
        const double fl = jump ? smoother(kHighCut).current() : smoother(kHighCut).advance(m);
        const double q = 0.7071067811865476;
        const auto ch = dsp::to_svf(dsp::design_matched({dsp::Shape::HighPass, fh, q, 0.0}, sample_rate()));
        const auto cl = dsp::to_svf(dsp::design_matched({dsp::Shape::LowPass, fl, q, 0.0}, sample_rate()));
        if (jump) {
            hp_ramp_.set(ch);
            lp_ramp_.set(cl);
        } else {
            hp_ramp_.ramp_to(ch, m);
            lp_ramp_.ramp_to(cl, m);
        }
    }

    bool prepared_ = false;
    std::vector<std::uint32_t> table_;  // kSizeSteps x kLines lengths
    dsp::Fdn fdn_;
    dsp::DelayLine pre_[2];
    Tap tap_[2];
    dsp::SchroederAllpass ap_[2][kAllpasses];
    dsp::SchroederAllpass spread_[2][kSpreadAllpasses];
    std::uint32_t early_same_[2][kEarlySame] = {};
    std::uint32_t early_cross_[2][kEarlyCross] = {};
    dsp::SvfRamp hp_ramp_, lp_ramp_;
    dsp::SvfState hp_[2], lp_[2];
    dsp::DelayLine diffused_[2];
    Cluster cluster_, cluster_old_;
    std::int64_t cluster_size_ = -1;
    std::uint32_t cluster_fade_ = 0;
    dsp::LinearSmoother freeze_;
    dsp::LinearSmoother follow_;  // the early pattern, 0 fixed to 1 following the size
    SpaceStage spaces_;
    int space_ = kClassic;  // the one that runs
    std::uint32_t fade_len_ = 1;
    std::uint32_t ctl_left_ = 0;
};

}  // namespace

std::unique_ptr<Processor> make_reverb() { return std::make_unique<Reverb>(); }

}  // namespace sonora::native
