// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/dsp/as2a_audio.h"

#include <algorithm>
#include <cmath>

#include "sonora/dsp/as2a_tubes.h"
#include "sonora/dsp/denormals.h"
#include "sonora/dsp/math.h"

namespace sonora::dsp {

namespace {

// Table grids (as2a_tables.h): fine enough for 5e-6 (12AX7) and 1e-4 (output
// triode) relative error in the plate current; the plate axis to 480 V, past
// the centre tap's 220 V plus the swing the transformer allows.
constexpr double kAx7GridLo = -8.0, kAx7GridHi = 8.0, kAx7GridStep = 0.0625;
constexpr double kOutGridLo = -30.0, kOutGridHi = 8.0, kOutGridStep = 0.125;
constexpr double kPlateHi = 480.0, kPlateStep = 4.0;
// GAIN is smoothed by two cascaded one-pole sections, per sample. A host
// delivers automation in steps (one per 128-frame block in the zipper sweep);
// each step leaves a ripple at the block rate on the make-up gain, and a
// second pole takes it down by about another 20 dB (the one 5 ms pole read
// -47 dBFS of HF residue on a full-range GAIN sweep, bar -60).
constexpr double kGainSmoothSeconds = 0.008;
constexpr double kInputClampUnits = 64.0;  // +36 dBFS: beyond this the circuit is saturated anyway
constexpr int kCalibrationPeriodSamples = 48;
constexpr int kCalibrationWarmPeriods = 40, kCalibrationMeasurePeriods = 40;

}  // namespace

bool As2aAudioPath::prepare(double sample_rate, std::uint32_t oversample_factor, std::uint32_t max_block) {
    if (!(sample_rate >= 8000.0) || max_block == 0) return false;
    if (!os_.prepare(oversample_factor, 1, max_block)) return false;
    if (!key_os_.prepare(oversample_factor, 1, max_block)) return false;
    factor_ = oversample_factor;
    max_block_ = max_block;
    sample_rate_ = sample_rate;
    const double dt = 1.0 / (sample_rate * factor_);

    tube_ax7_.dev = as2a::device_12ax7();
    tube_out_.dev = as2a::device_output_standin();
    tube_ax7_.table = tube_out_.table = nullptr;
    if (factor_ == 1) {
        if (!table_ax7_.build(tube_ax7_.dev, kAx7GridLo, kAx7GridHi, kAx7GridStep, kPlateHi, kPlateStep)) return false;
        if (!table_out_.build(tube_out_.dev, kOutGridLo, kOutGridHi, kOutGridStep, kPlateHi, kPlateStep)) return false;
        tube_ax7_.table = &table_ax7_;
        tube_out_.table = &table_out_;
    }
    input_.prepare(dt);
    input_.set_limit_closed(true);
    input_.snap_limit();
    key_input_.prepare(dt);
    key_input_.set_limit_closed(true);
    key_input_.snap_limit();
    if (!pre_.prepare(dt, &tube_ax7_)) return false;
    if (!out_.prepare(dt, &tube_out_, pre_)) return false;
    scratch_.assign(max_block, 0.0f);
    key_scratch_.assign(max_block, 0.0f);
    gain_coef_ = 1.0 - std::exp(-1.0 / (kGainSmoothSeconds * sample_rate));
    gain_target_ = 1.0;

    trim_ = 1.0;
    circuit_gain_ = measure_circuit_gain();
    if (!(circuit_gain_ > 0.0) || !std::isfinite(circuit_gain_)) return false;
    trim_ = 1.0 / circuit_gain_;
    reset();
    return true;
}

double As2aAudioPath::measure_circuit_gain() {
    const int period = kCalibrationPeriodSamples;
    const int total = (kCalibrationWarmPeriods + kCalibrationMeasurePeriods) * period;
    std::vector<float> x(static_cast<std::size_t>(total)), y(static_cast<std::size_t>(total));
    for (int i = 0; i < total; ++i)
        x[static_cast<std::size_t>(i)] =
            static_cast<float>(as2a::kCalibrationLevel * std::sin(kTwoPi * i / period));
    gain_ = gain_mid_ = gain_target_ = 1.0;
    reset();
    process(x.data(), y.data(), total, nullptr, nullptr);
    double sx = 0.0, sy = 0.0;
    for (int i = kCalibrationWarmPeriods * period; i < total; ++i) {
        sx += static_cast<double>(x[static_cast<std::size_t>(i)]) * x[static_cast<std::size_t>(i)];
        sy += static_cast<double>(y[static_cast<std::size_t>(i)]) * y[static_cast<std::size_t>(i)];
    }
    return sx > 0.0 ? std::sqrt(sy / sx) : 0.0;
}

void As2aAudioPath::reset() noexcept SONORA_RT {
    os_.reset();
    key_os_.reset();
    input_.reset();
    key_input_.reset();
    pre_.reset();
    out_.reset();
    gain_ = gain_mid_ = gain_target_;
}

void As2aAudioPath::set_output_gain_db(float db) noexcept {
    if (!std::isfinite(db)) db = 0.0f;
    db = std::min(24.0f, std::max(-12.0f, db));
    gain_target_ = db_to_gain(db);
}

double As2aAudioPath::step(double u, double shunt_ohms, double& node_a) noexcept SONORA_RT {
    const double v_primary = u * as2a::kRefPeakVolts * trim_;
    const as2a::InputNetwork::Drive d = input_.tick(v_primary, shunt_ohms);
    node_a = d.node_a;
    const as2a::Preamp::Out p = pre_.tick(d.vd, d.rth, out_.plate_coupler(), out_.cathode_coupler());
    return out_.tick(p.vp2, p.vk2) * (1.0 / as2a::kRefPeakVolts);
}

void As2aAudioPath::process(const float* in, float* out, int n, const float* shunt_ohms,
                            float* node_a_out) noexcept SONORA_RT {
    if (n <= 0) return;
    const DenormalGuard guard;
    const int f = static_cast<int>(factor_);
    const double inv_f = 1.0 / f;
    const double tap_scale = inv_f / trim_;  // mean of the sub-steps, at the plan's scale
    int pos = 0;
    while (pos < n) {
        const int nn = std::min(n - pos, static_cast<int>(max_block_));
        for (int i = 0; i < nn; ++i) {
            const double v = static_cast<double>(in[pos + i]);
            scratch_[static_cast<std::size_t>(i)] =
                static_cast<float>(std::isfinite(v) ? clamp(v, -kInputClampUnits, kInputClampUnits) : 0.0);
        }
        double* hi = os_.up(0, scratch_.data(), static_cast<std::uint32_t>(nn));
        for (int i = 0; i < nn; ++i) {
            gain_mid_ += gain_coef_ * (gain_target_ - gain_mid_);
            gain_ += gain_coef_ * (gain_mid_ - gain_);
            const double shunt = shunt_ohms != nullptr ? static_cast<double>(shunt_ohms[pos + i])
                                                       : as2a::kCellDarkOhms;
            double tap_sum = 0.0;
            for (int k = 0; k < f; ++k) {
                double a = 0.0;
                hi[i * f + k] = step(hi[i * f + k], shunt, a) * gain_;
                tap_sum += a;
            }
            if (node_a_out != nullptr) node_a_out[pos + i] = static_cast<float>(tap_sum * tap_scale);
        }
        os_.down(0, out + pos, static_cast<std::uint32_t>(nn));
        pos += nn;
    }
}

void As2aAudioPath::process_key(const float* key, int n, const float* shunt_ohms,
                                float* node_a_out) noexcept SONORA_RT {
    if (n <= 0 || node_a_out == nullptr) return;
    const DenormalGuard guard;
    const int f = static_cast<int>(factor_);
    const double tap_scale = (1.0 / f) / trim_;  // as process(): the mean of the sub-steps, at the plan's scale
    int pos = 0;
    while (pos < n) {
        const int nn = std::min(n - pos, static_cast<int>(max_block_));
        for (int i = 0; i < nn; ++i) {
            const double v = static_cast<double>(key[pos + i]);
            key_scratch_[static_cast<std::size_t>(i)] =
                static_cast<float>(std::isfinite(v) ? clamp(v, -kInputClampUnits, kInputClampUnits) : 0.0);
        }
        const double* hi = key_os_.up(0, key_scratch_.data(), static_cast<std::uint32_t>(nn));
        for (int i = 0; i < nn; ++i) {
            const double shunt = shunt_ohms != nullptr ? static_cast<double>(shunt_ohms[pos + i])
                                                       : as2a::kCellDarkOhms;
            double tap_sum = 0.0;
            for (int k = 0; k < f; ++k)
                tap_sum += key_input_.node_a(hi[i * f + k] * as2a::kRefPeakVolts * trim_, shunt);
            node_a_out[pos + i] = static_cast<float>(tap_sum * tap_scale);
        }
        pos += nn;
    }
}

As2aAudioPath::OperatingPoint As2aAudioPath::operating_point() const noexcept {
    OperatingPoint op;
    op.v1_ip = pre_.v1_plate_current();
    op.v2_ip = pre_.v2_plate_current();
    op.v3_ip = out_.plate_current();
    op.v3_plate_volts = out_.plate_volts();
    op.reflected_load_ohms = out_.reflected_load_ohms();
    return op;
}

double As2aAudioPath::mean_passes() const noexcept {
    const double samples = static_cast<double>(pre_.samples());
    if (samples <= 0.0) return 0.0;
    return static_cast<double>(pre_.passes() + out_.passes()) / (3.0 * samples);
}

std::uint64_t As2aAudioPath::restarts() const noexcept { return pre_.restarts() + out_.restarts(); }

}  // namespace sonora::dsp
