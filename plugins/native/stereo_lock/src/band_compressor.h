// SPDX-License-Identifier: GPL-3.0-or-later
//
// One band's mid/side compressor (ADR-0388), after the band's correction. A
// feed-forward gain computer (dsp::compressor_curve_db, 6 dB soft knee) on a
// held peak, with the attack and release on the gain reduction in dB
// (Giannoulis, Massberg, Reiss, "Digital Dynamic Range Compressor Design",
// JAES 60(6), 2012). It runs once per control block and the gains are
// interpolated per sample. Its output is a delta in phase with the band, so
// it has no latency, and while off it adds exactly nothing.
#pragma once

#include <cmath>
#include <cstdint>

#include "band_corrector.h"
#include "sonora/rt.h"

namespace sonora::native::stereo_lock {

struct CompSettings {
    bool mid = false, side = false;  // which part is compressed; both: linked
    double threshold_db = -24.0;
    double ratio = 2.0;
    double makeup_db = 0.0;
    Ballistics ballistics;
};

class BandCompressor {
public:
    // Not real-time.
    void prepare(double sample_rate) noexcept;
    void reset() noexcept;

    // Control rate: the gains the next `frames` samples ramp to.
    void update(const CompSettings& s, std::uint32_t frames) noexcept SONORA_RT;

    // True while the band adds exactly nothing: the caller skips it. The
    // detector then has no signal, and starts from silence when switched on.
    bool idle() const noexcept { return idle_; }

    // Sample `i` of the block, of the corrected band; dl, dr: what to add.
    void apply(std::uint32_t i, double l, double r, double& dl, double& dr) noexcept SONORA_RT {
        const double m = 0.5 * (l + r), s = 0.5 * (l - r);
        mid_.hear(m);
        side_.hear(s);
        const double t = static_cast<double>(i + 1) * inv_frames_;
        const double dm = m * mid_.delta(t), ds = s * side_.delta(t);
        dl = dm + ds;
        dr = dm - ds;
    }

    // What is turned down now, dB >= 0, make-up not counted.
    double mid_reduction_db() const noexcept { return mid_.reduction_db(); }
    double side_reduction_db() const noexcept { return side_.reduction_db(); }

private:
    struct Part {
        double peak = 0.0;       // of the running hold window
        double last_peak = 0.0;  // of the one before it
        double gr_db = 0.0;
        double fade = 0.0;       // 0 off .. 1 on, linear in time
        double from = 0.0, to = 0.0;  // gain minus one, so off is exactly zero
        void hear(double x) noexcept {
            const double a = std::fabs(x);
            if (a > peak) peak = a;
        }
        double level() const noexcept { return peak > last_peak ? peak : last_peak; }
        double delta(double t) const noexcept { return from + t * (to - from); }
        double weight() const noexcept { return fade * fade * (3.0 - 2.0 * fade); }
        double reduction_db() const noexcept { return weight() * gr_db; }
        void turn_window() noexcept {
            last_peak = peak;
            peak = 0.0;
        }
        bool silent() const noexcept { return fade == 0.0 && from == 0.0 && to == 0.0; }
    };
    void step(Part& p, bool on, double level, const CompSettings& s, double fade_step) noexcept SONORA_RT;

    Part mid_, side_;
    double fade_samples_ = 480.0;
    std::uint32_t window_ = 600;
    std::uint32_t window_left_ = 600;
    double inv_frames_ = 1.0;
    bool idle_ = true;
};

}  // namespace sonora::native::stereo_lock
