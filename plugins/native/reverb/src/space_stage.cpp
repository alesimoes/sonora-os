// SPDX-License-Identifier: GPL-3.0-or-later
#include "space_stage.h"

#include <cmath>

#include "sonora/dsp/math.h"
#include "sonora/native/reverb.h"

namespace sonora::native::reverb {

namespace {

struct EarlyTap {
    double ms, gain;
};

struct Space {
    double scale_min, scale_max;  // of SpaceFdn's 25 to 83 ms lines, at Size 0 and 100 %
    double coupling;              // how much the halves exchange on each pass
    double late_ms;               // when the late sound starts, at Size 100 %
    double late_gain, direct;     // of the network, and of its input
    double trim;                  // brings the wet level to Classic's
    EarlyTap own[2][SpaceStage::kEarly];    // each output, from its own input
    EarlyTap cross[2][SpaceStage::kCross];  // and from the other one
};

constexpr int kSpaces = 4;
// Times at Size 100 %. A plate has no walls: it is dense from the first
// sample. The gains alternate in sign so the pattern adds little bass.
constexpr Space kRows[kSpaces] = {
    // Plate
    {0.50, 1.00, 0.50, 0.0, 1.05, 0.10, 1.26, {}, {}},
    // Chamber
    {0.45, 1.10, 0.40, 8.0, 0.90, 0.05, 1.26,
     {{{5.1, 0.21}, {9.3, -0.17}, {14.9, 0.15}, {21.7, -0.12}, {29.1, 0.09}},
      {{5.9, 0.21}, {10.3, -0.17}, {16.1, 0.15}, {23.3, -0.12}, {31.7, 0.09}}},
     {{{11.7, 0.07}, {18.3, -0.06}, {26.3, 0.05}, {35.9, -0.04}},
      {{12.9, 0.07}, {19.7, -0.06}, {28.1, 0.05}, {37.7, -0.04}}}},
    // Room
    {0.35, 0.90, 0.45, 6.0, 0.75, 0.05, 1.12,
     {{{3.7, 0.33}, {8.3, -0.22}, {13.1, 0.18}, {19.3, 0.13}, {24.7, -0.10}},
      {{4.3, 0.33}, {9.1, -0.22}, {14.3, 0.18}, {20.9, 0.13}, {27.1, -0.10}}},
     {{{10.9, 0.11}, {16.3, -0.09}, {22.9, 0.07}, {30.1, -0.05}},
      {{11.9, 0.11}, {17.7, -0.09}, {24.1, 0.07}, {31.9, -0.05}}}},
    // Hall
    {0.80, 1.60, 0.35, 24.0, 1.15, 0.0, 1.33,
     {{{13.7, 0.16}, {24.1, -0.14}, {35.3, 0.12}, {47.9, -0.10}, {62.3, 0.08}},
      {{15.1, 0.16}, {26.3, -0.14}, {37.9, 0.12}, {51.1, -0.10}, {65.9, 0.08}}},
     {{{29.3, 0.08}, {41.9, -0.07}, {55.7, 0.05}, {71.1, -0.04}},
      {{31.7, 0.08}, {44.3, -0.07}, {58.9, 0.05}, {74.3, -0.04}}}},
};
constexpr double kLongestMs = 74.3;
constexpr std::uint32_t kSizes = 101;
constexpr std::uint32_t kLines = dsp::SpaceFdn::kLines;
// Size scales the times too: the walls come nearer with the room.
constexpr double kNearest = 0.35;
constexpr double kAirHz = 9000.0;  // the reflections' treble, one pole
constexpr std::uint32_t kLate = SpaceStage::kTaps - 1;

int row(int space) noexcept { return dsp::clamp(space - kPlate, 0, kSpaces - 1); }

}  // namespace

void SpaceStage::prepare(double sample_rate, std::uint32_t max_predelay, const double (&diffuser_ms)[2][kAllpasses]) {
    fs_ = sample_rate;
    table_.assign(static_cast<std::size_t>(kSpaces) * kSizes * kLines, 0u);
    std::uint32_t longest = 1;
    for (int s = 0; s < kSpaces; ++s) {
        for (std::uint32_t z = 0; z < kSizes; ++z) {
            std::uint32_t* m = &table_[(static_cast<std::size_t>(s) * kSizes + z) * kLines];
            dsp::SpaceFdn::lengths_for(kRows[s].scale_min + (kRows[s].scale_max - kRows[s].scale_min) * z / 100.0, fs_, m);
            for (std::uint32_t i = 0; i < kLines; ++i) longest = m[i] > longest ? m[i] : longest;
        }
    }
    fdn_.prepare(fs_, longest);
    const std::uint32_t need = max_predelay + static_cast<std::uint32_t>(std::ceil(kLongestMs * 1e-3 * fs_)) + 2;
    std::uint32_t size = 1;
    while (size < need) size <<= 1;
    mask_ = size - 1;
    for (int c = 0; c < 2; ++c) {
        pre_[c].assign(size, 0.0f);
        for (std::uint32_t a = 0; a < kAllpasses; ++a) {
            ap_[c][a].prepare(static_cast<std::uint32_t>(std::lround(diffuser_ms[c][a] * 1e-3 * fs_)));
        }
    }
    air_step_ = 1.0 - std::exp(-dsp::kTwoPi * kAirHz / fs_);
    pos_ = age_ = 0;
}

const std::uint32_t* SpaceStage::lengths(int space, std::uint32_t size_percent) const noexcept {
    return &table_[(static_cast<std::size_t>(row(space)) * kSizes + dsp::clamp(size_percent, 0u, kSizes - 1)) * kLines];
}

void SpaceStage::tap_times(const Settings& s, std::uint32_t (&out)[2][kTaps]) const noexcept {
    const Space& sp = kRows[row(s.space)];
    const double scale = (kNearest + (1.0 - kNearest) * 0.01 * size_) * 1e-3 * fs_;
    const auto at = [&](double ms) { return s.predelay + static_cast<std::uint32_t>(std::lround(ms * scale)); };
    for (int c = 0; c < 2; ++c) {
        for (std::uint32_t k = 0; k < kEarly; ++k) out[c][k] = at(sp.own[c][k].ms);
        for (std::uint32_t k = 0; k < kCross; ++k) out[c][kEarly + k] = at(sp.cross[c][k].ms);
        out[c][kLate] = at(sp.late_ms);
    }
}

void SpaceStage::snap(const Settings& to) noexcept {
    space_ = to.space;
    size_ = to.size_percent;
    tap_times(to, cur_);
    tap_times(to, old_);
    fade_pos_ = fade_len_ = 0;
    fdn_.set_coupling(kRows[row(space_)].coupling);
    fdn_.set_swing(to.motion * dsp::SpaceFdn::kMaxSwingSeconds);
    fdn_.set_lengths(lengths(space_, size_), 0, true);
    fdn_.set_decay(to.decay, 0);
}

void SpaceStage::start(const Settings& to) noexcept {
    pos_ = age_ = 0;
    air_[0] = air_[1] = 0.0;
    for (auto& channel : ap_) {
        for (auto& a : channel) a.reset();
    }
    snap(to);
    fdn_.reset();
}

void SpaceStage::control(const Settings& to, bool decay_moving, bool frozen, std::uint32_t ramp, std::uint32_t fade) noexcept {
    bool redesign = decay_moving;
    // The taps and the lines share a size, so both wait for both to rest.
    if (fade_pos_ >= fade_len_ && !fdn_.fading()) {
        if (to.size_percent != size_ && !frozen) {
            size_ = to.size_percent;
            fdn_.set_lengths(lengths(space_, size_), fade, false);
            redesign = true;  // each line's absorption follows its length
        }
        std::uint32_t want[2][kTaps];
        tap_times(to, want);
        bool differ = false;
        for (int c = 0; c < 2; ++c) {
            for (std::uint32_t t = 0; t < kTaps; ++t) differ |= want[c][t] != cur_[c][t];
        }
        if (differ) {
            for (int c = 0; c < 2; ++c) {
                for (std::uint32_t t = 0; t < kTaps; ++t) {
                    old_[c][t] = cur_[c][t];
                    cur_[c][t] = want[c][t];
                }
            }
            fade_len_ = fade;
            fade_pos_ = 0;
        }
    }
    if (redesign) fdn_.set_decay(to.decay, ramp);
    fdn_.set_swing(to.motion * dsp::SpaceFdn::kMaxSwingSeconds);
}

// Tap `t` of output `channel`, read from input `source`; w is how far the
// crossfade to the new time has come.
double SpaceStage::tap(int source, int channel, std::uint32_t t, double w) const noexcept {
    const double now = back(source, cur_[channel][t]);
    return w >= 1.0 ? now : (1.0 - w) * back(source, old_[channel][t]) + w * now;
}

void SpaceStage::tick(double in_l, double in_r, double diffusion_g, double spread, double freeze, double& out_l,
                      double& out_r) noexcept {
    const Space& sp = kRows[row(space_)];
    const double mid = 0.5 * (in_l + in_r), side = 0.5 * spread * (in_l - in_r);
    pos_ = (pos_ + 1) & mask_;
    if (age_ <= mask_) ++age_;
    pre_[0][pos_] = static_cast<float>(mid + side);
    pre_[1][pos_] = static_cast<float>(mid - side);
    double w = 1.0;
    if (fade_pos_ < fade_len_) {
        w = 0.5 - 0.5 * std::cos(dsp::kPi * (static_cast<double>(fade_pos_) / fade_len_));
        ++fade_pos_;
    }
    double x[2], early[2];
    for (int c = 0; c < 2; ++c) {
        double v = tap(c, c, kLate, w);
        for (auto& a : ap_[c]) v = a.tick(v, diffusion_g);
        x[c] = v;
        double e = 0.0;
        if (sp.own[c][0].gain != 0.0) {
            for (std::uint32_t k = 0; k < kEarly; ++k) e += sp.own[c][k].gain * tap(c, c, k, w);
            for (std::uint32_t k = 0; k < kCross; ++k) e += sp.cross[c][k].gain * tap(1 - c, c, kEarly + k, w);
        }
        air_[c] += air_step_ * (e - air_[c]);
        early[c] = air_[c];
    }
    double late[2];
    fdn_.tick(x[0], x[1], freeze, late[0], late[1]);
    // Freeze shuts the input: what bypasses the network goes with it.
    const double open = 1.0 - freeze;
    const auto sum = [&](int c) { return sp.trim * (sp.late_gain * (late[c] + open * sp.direct * x[c]) + open * early[c]); };
    out_l = sum(0);
    out_r = sum(1);
}

}  // namespace sonora::native::reverb
