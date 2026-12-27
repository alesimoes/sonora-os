// SPDX-License-Identifier: GPL-3.0-or-later
#include "audition.h"

#include <cmath>

#include "sonora/dsp/math.h"

namespace sonora::native::mastering2 {

namespace {
constexpr double kFadeSeconds = 0.010;
constexpr double kMatchSeconds = 0.3;
constexpr double kMatchRangeDb = 24.0;
constexpr std::uint64_t kMomentarySteps = 40, kShortTermSteps = 300;  // of 10 ms
// A phone's speaker: little under 400 Hz, and the network's top octave gone.
constexpr double kPhoneLowHz = 400.0, kPhoneHighHz = 9000.0;

void aim(dsp::LinearSmoother& s, double target, bool jump) noexcept {
    if (jump) s.reset(target);
    // set_target() starts the ramp again, so only on a change.
    else if (s.target() != target) s.set_target(target);
}
bool idle(const dsp::LinearSmoother& s) noexcept { return !s.moving() && s.current() == 0.0; }
}  // namespace

bool Audition::prepare(double sample_rate, std::uint32_t max_frames, std::uint32_t channels, std::uint32_t latency) {
    rate_ = sample_rate;
    channels_ = channels;
    latency_ = latency;
    for (std::uint32_t c = 0; c < channels; ++c) {
        line_[c].assign(latency + 1, 0.0f);
        dry_[c].assign(max_frames, 0.0f);
    }
    if (!master_.prepare(sample_rate, channels) || !input_.prepare(sample_rate, channels, nullptr, false)) return false;
    const auto ramp = static_cast<std::uint32_t>(std::lround(kFadeSeconds * sample_rate));
    for (auto* s : {&ab_, &delta_, &mono_, &phone_}) {
        s->set_ramp_samples(ramp);
        s->reset(0.0);
    }
    dsp::FilterSpec hp[5];
    dsp::butterworth_sections(4, true, kPhoneLowHz, hp);  // two sections
    phone_c_[0] = dsp::design_matched(hp[0], sample_rate);
    phone_c_[1] = dsp::design_matched(hp[1], sample_rate);
    dsp::FilterSpec lp;
    lp.shape = dsp::Shape::LowPass;
    lp.freq_hz = kPhoneHighHz;
    phone_c_[2] = dsp::design_matched(lp, sample_rate);
    reset();
    return true;
}

void Audition::reset() noexcept {
    for (auto& l : line_) {
        for (float& v : l) v = 0.0f;
    }
    pos_ = 0;
    master_.reset();
    input_.reset();
    gain_ = 1.0;
    for (auto& s : phone_s_) s.reset();
}

void Audition::delay_input(const float* const* input, std::uint32_t frames) noexcept {
    const std::uint32_t len = latency_ + 1;
    for (std::uint32_t i = 0; i < frames; ++i) {
        const std::uint32_t read = pos_ + 1 == len ? 0 : pos_ + 1;
        for (std::uint32_t c = 0; c < channels_; ++c) {
            line_[c][pos_] = input[c][i];
            dry_[c][i] = line_[c][read];
        }
        pos_ = read;
    }
}

double Audition::wanted_gain() const noexcept {
    const std::uint64_t steps = master_.steps();
    if (steps < kMomentarySteps) return gain_;
    const bool full = steps >= kShortTermSteps;
    const double out = full ? master_.short_term_lufs() : master_.momentary_lufs();
    const double in = full ? input_.short_term_lufs() : input_.momentary_lufs();
    if (out < -70.0 || in < -70.0) return gain_;  // silence: hold
    return dsp::db_to_gain(dsp::clamp(out - in, -kMatchRangeDb, kMatchRangeDb));
}

void Audition::select(const AuditionModes& m) noexcept {
    const bool none = m.offline;
    aim(ab_, !none && m.ab ? 1.0 : 0.0, none);
    aim(delta_, !none && m.delta && !m.ab ? 1.0 : 0.0, none);
    aim(mono_, !none && m.check == kCheckMono ? 1.0 : 0.0, none);
    aim(phone_, !none && m.check == kCheckPhone ? 1.0 : 0.0, none);
}

double Audition::phone(double mono) noexcept {
    for (std::uint32_t k = 0; k < kPhoneSections; ++k) mono = phone_s_[k].tick(phone_c_[k], mono);
    return mono;
}

void Audition::listen(float* const* io, std::uint32_t frames, double gain_step) noexcept {
    double g = gain_;
    for (std::uint32_t i = 0; i < frames; ++i) {
        g += gain_step;
        const double ab = ab_.next(), delta = delta_.next(), mono = mono_.next(), phone_mix = phone_.next();
        double x[2] = {0.0, 0.0};
        double sum = 0.0;
        for (std::uint32_t c = 0; c < channels_; ++c) {
            const double master = io[c][i];
            const double dry = g * dry_[c][i];
            // delta is master - dry, so both terms take the dry signal once.
            x[c] = master * (1.0 - ab) + dry * (ab - delta);
            sum += x[c];
        }
        const double m = sum / channels_;
        const double p = phone(m);
        for (std::uint32_t c = 0; c < channels_; ++c) {
            io[c][i] = static_cast<float>(x[c] * (1.0 - mono - phone_mix) + m * mono + p * phone_mix);
        }
    }
}

void Audition::process(float* const* io, const float* const* input, std::uint32_t frames,
                       const AuditionModes& modes) noexcept {
    delay_input(input, frames);
    master_.process(io, frames);
    const float* dry[2] = {dry_[0].data(), channels_ > 1 ? dry_[1].data() : nullptr};
    input_.process(dry, frames);
    const double target =
        gain_ + (wanted_gain() - gain_) * (1.0 - std::exp(-static_cast<double>(frames) / (kMatchSeconds * rate_)));
    select(modes);
    if (idle(ab_) && idle(delta_) && idle(mono_) && idle(phone_)) {
        for (auto& s : phone_s_) s.reset();
    } else {
        listen(io, frames, (target - gain_) / frames);
    }
    gain_ = target;
}

}  // namespace sonora::native::mastering2
