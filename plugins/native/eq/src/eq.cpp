// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/native/eq.h"

#include <array>
#include <complex>
#include <cmath>
#include <vector>

#include "sonora/dsp/biquad.h"
#include "sonora/dsp/math.h"
#include "sonora/dsp/oversampling.h"
#include "sonora/native/processor_base.h"

#include "eq_bands.h"
#include "eq_region.h"

namespace sonora::native {

namespace {

using namespace eq;
using namespace eqdsp;

// Stages: 0-3 high-pass sections, 4-7 low-pass, 8 low shelf, 9 high
// shelf, 10-13 bells. Groups: 0 HPF, 1 LPF, 2 LS, 3 HS, 4-7 bells (kBands).
constexpr int kStages = 14;
constexpr int kGroups = kBands;
constexpr std::uint32_t kMaxCh = 2;
constexpr std::uint32_t kControl = 16;  // base-rate samples between retunes
// A dynamic band is redesigned only when its gain has moved this far: a
// settled detector then costs no design. A twentieth of the EQ's 0.1 dB bar.
constexpr double kDynStepDb = 0.005;

class Eq final : public ProcessorBase {
public:
    Eq() : ProcessorBase(eq_descriptor()) { publish_levels(kMeterIn, kMeterOut); }
    const UiHints* ui_hints() const noexcept override { return eqdsp::ui_hints(); }
    const ResponseModel* response() const noexcept override { return eq_response(); }

protected:
    bool on_prepare() override {
        factor_ = value(kMode) >= 0.5f ? 2u : 1u;
        irate_ = sample_rate() * factor_;
        if (!os_.prepare(factor_, channels(), max_frames(), 0.4535, 100.0)) return false;
        set_latency(os_.latency());
        st_.assign(channels(), {});
        work_.assign(static_cast<std::size_t>(channels()) * max_frames(), 0.0);
        bufs_.assign(channels(), nullptr);
        for (int g = 0; g < kGroups; ++g) dirty_[g] = true;
        hpf_sections_ = sections_for(static_cast<int>(value(kHpfSlope)));
        lpf_sections_ = sections_for(static_cast<int>(value(kLpfSlope)));
        for (int g = 0; g < kGroups; ++g) read_structure(g);
        for (int b = 0; b < kGainBands; ++b) update_times(b);
        retune(0, true);
        return true;
    }

    void on_reset() noexcept override {
        os_.reset();
        for (auto& ch : st_) {
            for (auto& s : ch) s.reset();
        }
        for (auto& r : region_) r.reset();
        phase_ = 0;
        for (int b = 0; b < kGainBands; ++b) {
            det_[b].reset();
            if (!dyn_[b]) continue;
            // Back to the band's set gain, as a fresh instance starts.
            delta_[b] = 0.0;
            dirty_[kFirstGainBand + b] = true;
            retune_gain_band(b, 0, true);
        }
    }

    void on_publish(Telemetry& t) noexcept override {
        for (int b = 0; b < kGainBands; ++b) {
            // A meter once written stays declared to the reader, so a band
            // that stops being dynamic keeps publishing, at 0.
            published_[b] = published_[b] || dyn_[b];
            if (published_[b]) t.meter(kDynMeterSlot + static_cast<std::uint32_t>(b), static_cast<float>(delta_[b]));
        }
    }

    void on_param(std::uint32_t index, bool jump) noexcept override {
        if (index == kHpfSlope) {
            // Applied at the bottom of a declick (or outside playback): the
            // section count changes, so the old sections' state is dropped.
            hpf_sections_ = sections_for(static_cast<int>(value(kHpfSlope)));
            for (auto& ch : st_) {
                for (int s = 0; s < 4; ++s) ch[s].reset();
            }
        } else if (index == kLpfSlope) {
            lpf_sections_ = sections_for(static_cast<int>(value(kLpfSlope)));
            for (auto& ch : st_) {
                for (int s = 4; s < 8; ++s) ch[s].reset();
            }
        }
        const int g = group_of(index);
        if (g >= 0) dirty_[g] = true;
        if (g >= 0 && index >= kBandExt) {
            read_structure(g);
            if (jump && g >= kFirstGainBand) update_times(g - kFirstGainBand);
        }
        if (jump && !st_.empty()) retune(0, true);
    }

    void render(const float* const* in, float* const* out, const float* const*, std::uint32_t,
                std::uint32_t frames) noexcept override {
        std::uint32_t pos = 0;
        while (pos < frames) {
            // Whole control periods; while a band is dynamic they run on
            // across blocks, so the block size never moves the detector.
            const std::uint32_t left = kControl - phase_;
            const std::uint32_t m = frames - pos < left ? frames - pos : left;
            render_block(in, out, pos, m);
            pos += m;
        }
    }

private:
    static int sections_for(int slope_index) noexcept {
        const int order = kSlopes[dsp::clamp(slope_index, 0, 5)] / 6;
        return order;  // the order; sections are computed from it
    }

    static int group_of(std::uint32_t index) noexcept {
        if (index >= kHpfOn && index <= kHpfSlope) return 0;
        if (index >= kLpfOn && index <= kLpfSlope) return 1;
        if (index >= kLowShelfOn && index <= kLowShelfQ) return 2;
        if (index >= kHighShelfOn && index <= kHighShelfQ) return 3;
        if (index == kHpfPlace || index == kHpfListen) return 0;
        if (index == kLpfPlace || index == kLpfListen) return 1;
        if (index >= kBandExt && index < kHpfPlace) return kFirstGainBand + static_cast<int>((index - kBandExt) / 7);
        if (index >= kBell1On && index < kBandExt) return 4 + static_cast<int>((index - kBell1On) / 4);
        return -1;
    }

    static std::uint32_t place_index(int g) noexcept {
        if (g < kFirstGainBand) return g == 0 ? kHpfPlace : kLpfPlace;
        return band_ext(g - kFirstGainBand, kBandPlace);
    }
    static std::uint32_t listen_index(int g) noexcept {
        if (g < kFirstGainBand) return g == 0 ? kHpfListen : kLpfListen;
        return band_ext(g - kFirstGainBand, kBandListen);
    }
    // Placement and type change at the bottom of a declick, so nothing needs
    // a crossfade. One channel has no side: every band works on it.
    void read_structure(int g) noexcept {
        const int was = place_[g];
        place_[g] = channels() == kMaxCh ? static_cast<int>(value(place_index(g))) : static_cast<int>(kPlaceStereo);
        if (g >= kFirstGainBand) type_[g - kFirstGainBand] = static_cast<int>(value(band_ext(g - kFirstGainBand, kBandType)));
        if (was == place_[g]) return;
        // What the band remembers is another signal's.
        for (auto& ch : st_) {
            if (g < kFirstGainBand) {
                for (int k = 0; k < 4; ++k) ch[4 * g + k].reset();
            } else {
                ch[6 + g].reset();
            }
        }
        region_[g].reset();
    }
    void update_times(int b) noexcept {
        det_[b].set_times(smoother(band_ext(b, kBandAttack)).current(), smoother(band_ext(b, kBandRelease)).current(),
                          sample_rate() / kControl);
    }
    // The band's region filter, running only while somebody hears it.
    void retune_region(int g, bool wanted, Region region, double f, double q, bool moving, std::uint32_t ramp) noexcept {
        if (wanted && !region_on_[g]) region_[g].reset();
        if (wanted && (moving || !region_on_[g] || ramp == 0)) region_[g].tune(region, f, q, irate_, region_on_[g] ? ramp : 0);
        region_on_[g] = wanted;
    }
    bool step_listen(int g, std::uint32_t m, bool jump) noexcept {
        ParamSmoother& s = smoother(listen_index(g));
        listen_from_[g] = s.current();
        listen_to_[g] = jump ? listen_from_[g] : s.advance(m);
        // Written to a file, not played to somebody: a Listen left on is not
        // printed.
        if (transport().offline) listen_from_[g] = listen_to_[g] = 0.0;
        return listen_from_[g] > 0.0 || listen_to_[g] > 0.0;
    }

    // Advances the band parameters by m base samples and moves each band
    // whose parameters move to its new design, ramped over the block.
    void retune(std::uint32_t m, bool jump) noexcept {
        const std::uint32_t ramp = jump ? 0 : m * factor_;
        // High- and low-pass: Butterworth cascades.
        for (int g = 0; g < 2; ++g) {
            const std::uint32_t f_idx = g == 0 ? kHpfFreq : kLpfFreq;
            const std::uint32_t on_idx = g == 0 ? kHpfOn : kLpfOn;
            ParamSmoother& fs = smoother(f_idx);
            const bool moving = fs.moving();
            const double f = jump ? fs.current() : fs.advance(m);
            w_from_[g] = smoother(on_idx).current();
            w_to_[g] = jump ? w_from_[g] : smoother(on_idx).advance(m);
            retune_region(g, step_listen(g, m, jump), g == 0 ? Region::Low : Region::High, f, 0.0, moving, ramp);
            if (!(dirty_[g] || moving)) continue;
            dirty_[g] = fs.moving();
            dsp::FilterSpec secs[5];
            const int order = g == 0 ? hpf_sections_ : lpf_sections_;
            const int n = dsp::butterworth_sections(order, g == 0, f, secs);
            n_secs_[g] = n;
            for (int k = 0; k < 4; ++k) {
                const int stage = 4 * g + k;
                if (k < n) {
                    const auto c = dsp::to_svf(dsp::design_matched(secs[k], irate_));
                    if (ramp == 0) ramp_[stage].set(c);
                    else ramp_[stage].ramp_to(c, ramp);
                }
            }
        }
        for (int b = 0; b < kGainBands; ++b) retune_gain_band(b, m, jump);
        any_dyn_ = any_region_ = false;
        for (int b = 0; b < kGainBands; ++b) any_dyn_ = any_dyn_ || dyn_[b];
        for (int g = 0; g < kGroups; ++g) any_region_ = any_region_ || region_on_[g];
        if (!any_dyn_) phase_ = 0;
    }

    // Shelves, bells and notches: the gain is scaled by the smoothed on/off,
    // so switching a band is a gain ramp to 0 dB, not a step.
    void retune_gain_band(int b, std::uint32_t m, bool jump) noexcept {
        const GainBand& id = kGainBandParams[b];
        const int g = kFirstGainBand + b;
        const auto step = [&](std::uint32_t i) { return jump ? smoother(i).current() : smoother(i).advance(m); };
        const bool moving = smoother(id.on).moving() || smoother(id.freq).moving() || smoother(id.gain).moving() ||
                            smoother(id.q).moving();
        const double on = step(id.on);
        const double fr = step(id.freq);
        const double gd = step(id.gain);
        const double q = step(id.q);
        const bool range_moving = smoother(band_ext(b, kBandRange)).moving();
        range_[b] = step(band_ext(b, kBandRange));
        threshold_[b] = step(band_ext(b, kBandThreshold));
        if (smoother(band_ext(b, kBandAttack)).moving() || smoother(band_ext(b, kBandRelease)).moving()) {
            step(band_ext(b, kBandAttack));
            step(band_ext(b, kBandRelease));
            update_times(b);
        }

        // A notch has no gain to move.
        const bool dyn = type_[b] != kTypeNotch && (range_[b] != 0.0 || range_moving) &&
                         (on > 0.0 || smoother(id.on).moving());
        if (dyn && !dyn_[b]) det_[b].reset();
        if (!dyn && delta_[b] != 0.0) {
            delta_[b] = 0.0;
            dirty_[g] = true;
        }
        dyn_[b] = dyn;

        const std::uint32_t ramp = jump ? 0 : m * factor_;
        const bool listened = step_listen(g, m, jump);
        retune_region(g, dyn || listened, region_of(type_[b]), fr, q, moving || dirty_[g], ramp);

        if (!(dirty_[g] || moving || delta_moved_[b])) return;
        // The detector speaks once a control period, at its start: its step is
        // spread over the whole of it, however the host cuts the blocks.
        const bool only_delta = !dirty_[g] && !moving && !jump;
        const std::uint32_t span = only_delta ? (kControl - phase_) * factor_ : ramp;
        delta_moved_[b] = false;
        dirty_[g] = smoother(id.on).moving() || smoother(id.freq).moving() || smoother(id.gain).moving() ||
                    smoother(id.q).moving();
        const double eff = (dyn ? gd + delta_[b] : gd) * on;
        const bool notch = type_[b] == kTypeNotch;
        const int stage = 6 + g;  // 8, 9, 10..13
        const bool was_active = active_[stage];
        active_[stage] = (notch ? on : eff) != 0.0 || dirty_[g] || dyn;
        if (!active_[stage]) {
            ramp_[stage].set(dsp::SvfCoeffs{});
            return;
        }
        if (!was_active) {
            // A band that was skipped resumes from rest, at 0 dB.
            for (auto& ch : st_) ch[stage].reset();
            ramp_[stage].set(dsp::to_svf(dsp::BiquadCoeffs{}));
        }
        auto c = dsp::to_svf(dsp::design_matched(band_spec(type_[b], fr, q, eff), irate_));
        if (notch) {
            // The SVF's output is linear in m0..m2, so this is the crossfade
            // between the input and the notch.
            c.m0 = 1.0 + on * (c.m0 - 1.0);
            c.m1 *= on;
            c.m2 *= on;
        }
        if (span == 0) ramp_[stage].set(c);
        else ramp_[stage].ramp_to(c, span);
    }

    // Runs one band on the signal it is placed on. Mid and side are half the
    // sum and half the difference, so the other one passes unchanged; the
    // band's state is then its first channel's.
    template <class Band>
    void on_placement(int g, double* v, std::uint32_t chs, Band&& band) noexcept {
        if (place_[g] == kPlaceStereo || chs != kMaxCh) {
            for (std::uint32_t c = 0; c < chs; ++c) v[c] = band(c, v[c]);
            return;
        }
        double mid = 0.5 * (v[0] + v[1]);
        double side = 0.5 * (v[0] - v[1]);
        if (place_[g] == kPlaceMid) mid = band(0u, mid);
        else side = band(0u, side);
        v[0] = mid + side;
        v[1] = mid - side;
    }

    // The regions somebody hears, from the EQ's input `x`: the detectors get
    // their envelopes, `heard` the listened ones. Returns how much of the
    // output Listen replaces, 0 to 1.
    double hear_regions(const double* x, double* heard, std::uint32_t chs, double t) noexcept {
        double most = 0.0;
        for (int g = 0; g < kGroups; ++g) {
            if (!region_on_[g]) continue;
            region_[g].advance();
            double part[kMaxCh] = {x[0], chs == kMaxCh ? x[1] : 0.0};
            double env2 = 0.0;
            // Only the placed part: the rest of the signal is not the band's.
            if (place_[g] != kPlaceStereo) {
                const double sign = place_[g] == kPlaceMid ? 1.0 : -1.0;
                const auto s = region_[g].tick(0, 0.5 * (part[0] + sign * part[1]));
                part[0] = s.out;
                part[1] = sign * s.out;
                env2 = s.env2;
            } else {
                for (std::uint32_t c = 0; c < chs; ++c) {
                    const auto s = region_[g].tick(static_cast<int>(c), part[c]);
                    part[c] = s.out;
                    env2 = s.env2 > env2 ? s.env2 : env2;
                }
            }
            if (g >= kFirstGainBand && dyn_[g - kFirstGainBand]) det_[g - kFirstGainBand].hear(env2);
            const double w = listen_from_[g] + (listen_to_[g] - listen_from_[g]) * t;
            for (std::uint32_t c = 0; c < chs; ++c) heard[c] += w * part[c];
            most = w > most ? w : most;
        }
        return most;
    }

    // The end of a control period: where every dynamic band goes next.
    void update_dynamics(std::uint32_t m) noexcept {
        if (!any_dyn_) return;
        phase_ += m;
        if (phase_ < kControl) return;
        phase_ = 0;
        for (int b = 0; b < kGainBands; ++b) {
            if (!dyn_[b]) continue;
            const double d = det_[b].update(threshold_[b], range_[b]);
            if (std::fabs(d - delta_[b]) < kDynStepDb) continue;
            delta_[b] = d;
            delta_moved_[b] = true;
        }
    }

    // Which of the two filters run this block: while switched on or fading.
    void arm_filters(bool* run_f) noexcept {
        for (int g = 0; g < 2; ++g) {
            run_f[g] = w_from_[g] > 0.0 || w_to_[g] > 0.0;
            if (!run_f[g] && !was_running_[g]) continue;
            if (!run_f[g]) {
                for (auto& ch : st_) {
                    for (int k = 0; k < 4; ++k) ch[4 * g + k].reset();
                }
            }
            was_running_[g] = run_f[g];
        }
    }

    // n samples of bufs_ at the internal rate through every band, in place.
    void run_bands(std::uint32_t n, std::uint32_t chs) noexcept {
        bool run_f[2];
        arm_filters(run_f);
        const double inv_n = 1.0 / n;
        const dsp::SvfState::Derived* d[kStages];
        for (std::uint32_t i = 0; i < n; ++i) {
            for (int s = 0; s < kStages; ++s) d[s] = &ramp_[s].next();
            const double t = (i + 1) * inv_n;
            double v[kMaxCh] = {bufs_[0][i], chs == kMaxCh ? bufs_[1][i] : 0.0};
            double heard[kMaxCh] = {0.0, 0.0};
            const double solo = any_region_ ? hear_regions(v, heard, chs, t) : 0.0;
            for (int g = 0; g < 2; ++g) {
                if (!run_f[g]) continue;
                const double w = w_from_[g] + (w_to_[g] - w_from_[g]) * t;
                on_placement(g, v, chs, [&](std::uint32_t c, double x) noexcept {
                    double y = x;
                    for (int k = 0; k < n_secs_[g]; ++k) y = st_[c][4 * g + k].tick(*d[4 * g + k], y);
                    return x + w * (y - x);
                });
            }
            for (int s = 8; s < kStages; ++s) {
                if (!active_[s]) continue;
                on_placement(s - 6, v, chs, [&](std::uint32_t c, double x) noexcept { return st_[c][s].tick(*d[s], x); });
            }
            for (std::uint32_t c = 0; c < chs; ++c) bufs_[c][i] = solo > 0.0 ? v[c] * (1.0 - solo) + heard[c] : v[c];
        }
    }

    void render_block(const float* const* in, float* const* out, std::uint32_t pos,
                      std::uint32_t m) noexcept {
        retune(m, false);
        const std::uint32_t chs = channels();
        for (std::uint32_t c = 0; c < chs; ++c) {
            if (factor_ == 1) {
                double* w = &work_[static_cast<std::size_t>(c) * max_frames()];
                for (std::uint32_t i = 0; i < m; ++i) w[i] = in[c][pos + i];
                bufs_[c] = w;
            } else {
                bufs_[c] = os_.up(c, in[c] + pos, m);
            }
        }
        run_bands(m * factor_, chs);
        update_dynamics(m);
        ParamSmoother& og = smoother(kOutput);
        for (std::uint32_t c = 0; c < chs; ++c) {
            if (factor_ == 1) {
                for (std::uint32_t i = 0; i < m; ++i) out[c][pos + i] = static_cast<float>(bufs_[c][i]);
            } else {
                os_.down(c, out[c] + pos, m);
            }
        }
        for (std::uint32_t i = 0; i < m; ++i) {
            const auto g = static_cast<float>(dsp::db_to_gain(og.next()));
            for (std::uint32_t c = 0; c < chs; ++c) out[c][pos + i] *= g;
        }
    }

    std::uint32_t factor_ = 1;
    double irate_ = 48000.0;
    dsp::Oversampler os_;
    dsp::SvfRamp ramp_[kStages];
    bool active_[kStages] = {};
    bool dirty_[kGroups] = {};
    int hpf_sections_ = 2, lpf_sections_ = 2;
    int n_secs_[2] = {1, 1};
    double w_from_[2] = {0.0, 0.0}, w_to_[2] = {0.0, 0.0};
    bool was_running_[2] = {false, false};
    // Placement, type, dynamics and Listen (ADR-0396).
    int place_[kGroups] = {};
    int type_[kGainBands] = {};
    double range_[kGainBands] = {}, threshold_[kGainBands] = {};
    double delta_[kGainBands] = {};  // dB the detector adds to the band's gain
    bool delta_moved_[kGainBands] = {};
    bool dyn_[kGainBands] = {};
    bool published_[kGainBands] = {};
    BandDetector det_[kGainBands];
    RegionFilter region_[kGroups];
    bool region_on_[kGroups] = {};
    double listen_from_[kGroups] = {}, listen_to_[kGroups] = {};
    bool any_dyn_ = false, any_region_ = false;
    std::uint32_t phase_ = 0;  // base samples into the detectors' control period
    std::vector<std::array<dsp::SvfState, kStages>> st_;
    std::vector<double> work_;
    std::vector<double*> bufs_;
};

}  // namespace

std::unique_ptr<Processor> make_eq() { return std::make_unique<Eq>(); }

}  // namespace sonora::native
