// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/native/eq.h"

#include <algorithm>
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
constexpr std::uint32_t kRun = 2 * kControl;  // the most samples a band runs at once, at 2x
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
        for (auto& l : level_) l.reset();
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
        const double seconds = since_publish_ / sample_rate();
        since_publish_ = 0;
        for (int b = 0; b < kGainBands; ++b) {
            const auto slot = static_cast<std::uint32_t>(b);
            if (!metered_[b]) level_[b].reset();
            level_published_[b] = level_published_[b] || metered_[b];
            if (level_published_[b]) t.meter(kLevelMeterSlot + slot, static_cast<float>(level_[b].read(seconds)));
            // A meter once written stays declared to the reader, so a band
            // that stops being dynamic keeps publishing, at 0.
            published_[b] = published_[b] || dyn_[b];
            if (published_[b]) t.meter(kDynMeterSlot + slot, static_cast<float>(delta_[b]));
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
        // An editor on screen asks for the spectrum: it also sees every band's
        // level, so a threshold can be set before the band has a range.
        watched_ = telemetry().spectrum_wanted();
        since_publish_ += frames;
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
    // The band's region filter, running only while somebody hears it (`heard`:
    // a detector or Listen, whose signal reaches the output) or an editor
    // shows its level (`shown`). It starts from rest when it is first heard,
    // shown before or not: an open editor never changes the sound.
    void retune_region(int g, bool heard, bool shown, Region region, double f, double q, bool moving,
                       std::uint32_t ramp) noexcept {
        const bool wanted = heard || shown;
        const bool fresh = heard ? !region_heard_[g] : !region_on_[g];
        if (wanted && fresh) region_[g].reset();
        if (wanted && (moving || fresh || ramp == 0)) region_[g].tune(region, f, q, irate_, fresh ? 0 : ramp);
        region_on_[g] = wanted;
        region_heard_[g] = heard;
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
            retune_region(g, step_listen(g, m, jump), false, g == 0 ? Region::Low : Region::High, f, 0.0, moving, ramp);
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
        const bool can_move = type_[b] != kTypeNotch && (on > 0.0 || smoother(id.on).moving());
        const bool dyn = can_move && (range_[b] != 0.0 || range_moving);
        if (dyn && !dyn_[b]) det_[b].reset();
        if (!dyn && delta_[b] != 0.0) {
            delta_[b] = 0.0;
            dirty_[g] = true;
        }
        dyn_[b] = dyn;

        const std::uint32_t ramp = jump ? 0 : m * factor_;
        const bool listened = step_listen(g, m, jump);
        metered_[b] = dyn || (can_move && watched_);
        retune_region(g, dyn || listened, metered_[b], region_of(type_[b]), fr, q, moving || dirty_[g], ramp);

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

    // The signal a band is placed on. Mid and side are half the sum and half
    // the difference, so the other one passes unchanged; the band's state is
    // then its first channel's.
    struct Placed {
        double *x0, *x1;  // what the band works on; x1 null for one channel
        double part[kRun], other[kRun];
    };
    void take_placed(int g, double* const* v, std::uint32_t chs, std::uint32_t n, Placed& p) const noexcept {
        p.x0 = v[0];
        p.x1 = chs == kMaxCh ? v[1] : nullptr;
        if (place_[g] == kPlaceStereo || chs != kMaxCh) return;
        const double sign = place_[g] == kPlaceMid ? 1.0 : -1.0;
        for (std::uint32_t i = 0; i < n; ++i) {
            p.part[i] = 0.5 * (v[0][i] + sign * v[1][i]);
            p.other[i] = 0.5 * (v[0][i] - sign * v[1][i]);
        }
        p.x0 = p.part;
        p.x1 = nullptr;
    }
    void put_placed(int g, double* const* v, std::uint32_t n, const Placed& p) const noexcept {
        if (p.x0 != p.part) return;
        const double sign = place_[g] == kPlaceMid ? 1.0 : -1.0;
        for (std::uint32_t i = 0; i < n; ++i) {
            v[0][i] = p.part[i] + p.other[i];
            v[1][i] = sign * (p.part[i] - p.other[i]);
        }
    }

    // One section over the run, both channels side by side: each sample waits
    // on the one before it, so the second channel comes almost free.
    void run_stage(int s, double* x0, double* x1, std::uint32_t n) noexcept {
        dsp::SvfRamp& ramp = ramp_[s];
        dsp::SvfState s0 = st_[0][s], s1 = x1 != nullptr ? st_[1][s] : dsp::SvfState{};
        if (ramp.moving()) {
            for (std::uint32_t i = 0; i < n; ++i) {
                const dsp::SvfState::Derived& d = ramp.next();
                x0[i] = s0.tick(d, x0[i]);
                if (x1 != nullptr) x1[i] = s1.tick(d, x1[i]);
            }
        } else {
            const dsp::SvfState::Derived d = ramp.derived();
            for (std::uint32_t i = 0; i < n; ++i) {
                x0[i] = s0.tick(d, x0[i]);
                if (x1 != nullptr) x1[i] = s1.tick(d, x1[i]);
            }
        }
        st_[0][s] = s0;
        if (x1 != nullptr) st_[1][s] = s1;
    }

    // The regions somebody hears, from the EQ's input: the detectors get their
    // envelopes, `heard` the listened ones and `solo` how much of the output
    // Listen replaces, 0 to 1. False when nothing is listened to.
    bool hear_regions(double (*heard)[kRun], double* solo, std::uint32_t n, std::uint32_t chs, double inv_n) noexcept {
        bool listened = false;
        for (int g = 0; g < kGroups; ++g) {
            if (!region_on_[g]) continue;
            double copy[kMaxCh][kRun];
            for (std::uint32_t c = 0; c < chs; ++c) std::copy(bufs_[c], bufs_[c] + n, copy[c]);
            double* v[kMaxCh] = {copy[0], copy[1]};
            Placed p;
            take_placed(g, v, chs, n, p);
            const double env2 = region_[g].run(p.x0, p.x1, n);
            if (g >= kFirstGainBand) {
                level_[g - kFirstGainBand].hear(env2);
                if (dyn_[g - kFirstGainBand]) det_[g - kFirstGainBand].hear(env2);
            }
            if (!(listen_from_[g] > 0.0 || listen_to_[g] > 0.0)) continue;
            if (!listened) {
                std::fill(solo, solo + n, 0.0);
                for (std::uint32_t c = 0; c < chs; ++c) std::fill(heard[c], heard[c] + n, 0.0);
                listened = true;
            }
            // Only the placed part: the rest of the signal is not the band's.
            std::fill(p.other, p.other + n, 0.0);
            put_placed(g, v, n, p);
            for (std::uint32_t i = 0; i < n; ++i) {
                const double w = listen_from_[g] + (listen_to_[g] - listen_from_[g]) * ((i + 1) * inv_n);
                for (std::uint32_t c = 0; c < chs; ++c) heard[c][i] += w * v[c][i];
                solo[i] = w > solo[i] ? w : solo[i];
            }
        }
        return listened;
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

    // n samples (at most kRun) of bufs_ at the internal rate through every band,
    // in place, one band after the other.
    void run_bands(std::uint32_t n, std::uint32_t chs) noexcept {
        bool run_f[2];
        arm_filters(run_f);
        const double inv_n = 1.0 / n;
        double heard[kMaxCh][kRun], solo[kRun];
        const bool listened = any_region_ && hear_regions(heard, solo, n, chs, inv_n);
        Placed p;
        for (int g = 0; g < 2; ++g) {
            if (!run_f[g]) continue;
            take_placed(g, bufs_.data(), chs, n, p);
            double* const x[kMaxCh] = {p.x0, p.x1};
            double y[kMaxCh][kRun];
            for (std::uint32_t c = 0; c < chs && x[c] != nullptr; ++c) std::copy(x[c], x[c] + n, y[c]);
            for (int k = 0; k < n_secs_[g]; ++k) run_stage(4 * g + k, y[0], p.x1 != nullptr ? y[1] : nullptr, n);
            for (std::uint32_t c = 0; c < chs && x[c] != nullptr; ++c) {
                for (std::uint32_t i = 0; i < n; ++i) {
                    const double w = w_from_[g] + (w_to_[g] - w_from_[g]) * ((i + 1) * inv_n);
                    x[c][i] += w * (y[c][i] - x[c][i]);
                }
            }
            put_placed(g, bufs_.data(), n, p);
        }
        for (int s = 8; s < kStages; ++s) {
            if (!active_[s]) continue;
            take_placed(s - 6, bufs_.data(), chs, n, p);
            run_stage(s, p.x0, p.x1, n);
            put_placed(s - 6, bufs_.data(), n, p);
        }
        settle_idle_ramps(run_f, n);
        if (!listened) return;
        for (std::uint32_t c = 0; c < chs; ++c) {
            for (std::uint32_t i = 0; i < n; ++i) {
                if (solo[i] > 0.0) bufs_[c][i] = bufs_[c][i] * (1.0 - solo[i]) + heard[c][i];
            }
        }
    }
    // A filter that is switched off still follows its frequency.
    void settle_idle_ramps(const bool* run_f, std::uint32_t n) noexcept {
        for (int s = 0; s < 8; ++s) {
            if (run_f[s / 4] && s % 4 < n_secs_[s / 4]) continue;
            for (std::uint32_t i = 0; i < n && ramp_[s].moving(); ++i) ramp_[s].next();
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
    bool region_on_[kGroups] = {}, region_heard_[kGroups] = {};
    // What the editor is told of each band's region.
    LevelMeter level_[kGainBands];
    bool metered_[kGainBands] = {}, level_published_[kGainBands] = {};
    bool watched_ = false;
    std::uint32_t since_publish_ = 0;  // base samples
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
