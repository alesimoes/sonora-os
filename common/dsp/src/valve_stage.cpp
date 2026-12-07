// SPDX-License-Identifier: GPL-3.0-or-later
//
// The valve stage facade (valve_stage.h, ADR-0357).
#include "sonora/dsp/valve_stage.h"

#include <cmath>

#include "sonora/dsp/denormals.h"
#include "sonora/dsp/math.h"

namespace sonora::dsp {

namespace {

// The plate on its DC load line for a grid at vgk: vp - B + Rp Ip = 0,
// solved by bisection over [vk, B]. Ip grows with Vpk, so the residual is
// monotone and bisection cannot miss; prepare time only, so its cost
// (60 law evaluations per node) does not matter.
double triode_plate_on_load_line(TriodeLaw law, const TriodeDevice& d, double supply,
                                 double r_plate, double vk, double vgk) {
    double lo = vk, hi = supply;
    auto g = [&](double vp) { return vp - supply + r_plate * triode_currents(law, d, vgk, vp - vk).ip; };
    if (g(lo) >= 0.0) return lo;
    for (int it = 0; it < 60; ++it) {
        const double mid = 0.5 * (lo + hi);
        if (g(mid) > 0.0) hi = mid; else lo = mid;
    }
    return 0.5 * (lo + hi);
}

double db_to_lin(double db) noexcept SONORA_RT { return std::exp(db * (std::log(10.0) / 20.0)); }

}  // namespace

bool ValveStage::build_curve() {
    const double r = kCurveRangeV;
    if (cfg_.kind == ValveKind::Pentode) {
        // Non-inverting: the plate falls as the grid rises.
        return curve_.build([this](double x) { return -pentode_.tick(x); }, -r, r, kCurvePoints);
    }
    // The triode's static curve: its cathode held at the operating point
    // (the bypass capacitor's job at audio frequencies), the plate on the
    // plate resistor's load line. Coupling capacitors and the Miller pole
    // are the Circuit solver's; this curve is what remains at DC.
    const TriodeStageCircuit& c = cfg_.triode_circuit;
    const double vk = triode_.op_voltage(TriodeStage::kK);
    const double vg = triode_.op_voltage(TriodeStage::kG);
    const TriodeLaw law = cfg_.triode_law;
    const TriodeDevice& d = cfg_.triode_device;
    const double vp0 = triode_plate_on_load_line(law, d, c.supply_v, c.r_plate, vk, vg - vk);
    return curve_.build(
        [&](double x) {
            return -(triode_plate_on_load_line(law, d, c.supply_v, c.r_plate, vk, vg + x - vk) - vp0);
        },
        -r, r, kCurvePoints);
}

bool ValveStage::build_circuit_level() {
    // A stage of its own, so the audio path's state is not disturbed, at a
    // fixed rate so the table does not depend on the host's. 0.1 s settles
    // the grid's blocking (Cin through Rgrid and Rleak, about 22 ms); the
    // next 50 ms (50 cycles of 1 kHz) are measured, DC removed as the
    // blocker removes it.
    TriodeStage t;
    if (!t.prepare(kLevelTableRate, cfg_.triode_law, cfg_.triode_circuit, cfg_.triode_device)) return false;
    double phase_deg = 0.0;
    t.small_signal_gain(1000.0, circuit_gain_, phase_deg);
    const auto steps = static_cast<std::size_t>(2.0 * kMaxDriveDb) + 1;
    circuit_rms_.assign(steps, 0.0);
    const std::size_t settle = 9600, measure = 4800;
    const double w = kTwoPi * 1000.0 / kLevelTableRate;
    for (std::size_t k = 0; k < steps; ++k) {
        t.reset();
        const double amp = kReferenceGridV * db_to_lin(static_cast<double>(k) - kMaxDriveDb);
        double sum = 0.0, sum2 = 0.0;
        for (std::size_t i = 0; i < settle + measure; ++i) {
            const double y = t.tick(amp * std::sin(w * static_cast<double>(i)));
            if (i < settle) continue;
            sum += y;
            sum2 += y * y;
        }
        const double mean = sum / measure;
        circuit_rms_[k] = std::sqrt(std::fmax(sum2 / measure - mean * mean, 0.0));
        if (!std::isfinite(circuit_rms_[k])) return false;
    }
    return circuit_gain_ > 0.0;
}

bool ValveStage::prepare(double sample_rate, std::uint32_t max_block, std::uint32_t oversample_factor) {
    prepared_ = false;
    const std::uint32_t f = oversample_factor;
    if (!(sample_rate > 0.0) || max_block == 0 || !(f == 1 || f == 2 || f == 4 || f == 8)) return false;
    fs_ = sample_rate;
    factor_ = f;
    max_block_ = max_block;
    if (!os_.prepare(f, 1, max_block)) return false;
    const double fs_top = sample_rate * static_cast<double>(f);
    if (cfg_.kind == ValveKind::Triode) {
        if (!triode_.prepare(fs_top, cfg_.triode_law, cfg_.triode_circuit, cfg_.triode_device)) return false;
    } else if (!pentode_.prepare(cfg_.pentode_circuit, cfg_.pentode_device)) {
        return false;
    }
    if (!build_curve()) return false;
    const bool triode_circuit = cfg_.kind == ValveKind::Triode && cfg_.solver == ValveSolver::Circuit;
    circuit_rms_.clear();
    if (triode_circuit && !build_circuit_level()) return false;
    player_ = curve_;
    pentode_.reset_iteration_stats();  // the table's solves are not the audio path's
    gain_.assign(max_block, 0.0);
    bias_v_.assign(max_block, 0.0);
    dc_r_ = std::exp(-kTwoPi * kDcBlockHz / fs_top);

    // Sag: R_series between the reservoir and the stage, the load the
    // stage's swing is a current through, and the supply's own time
    // constant for the average (see valve_stage.h).
    const SupplyCircuit& s = cfg_.supply;
    double r_series, r_load, tau, b_plus;
    if (cfg_.kind == ValveKind::Triode) {
        r_series = s.r_winding + s.r_filter1 + s.r_filter2;
        r_load = cfg_.triode_circuit.r_plate;
        tau = (s.r_filter1 + s.r_filter2) * s.c_filter2;
        b_plus = cfg_.triode_circuit.supply_v;
    } else {
        r_series = s.r_winding;
        r_load = cfg_.pentode_circuit.r_load;
        tau = s.r_winding * s.c_reservoir;
        b_plus = cfg_.pentode_circuit.supply_v;
    }
    sag_k_ = (r_load > 0.0 && b_plus > 0.0) ? r_series / (r_load * b_plus) : 0.0;
    sag_a_ = tau > 0.0 ? 1.0 - std::exp(-1.0 / (tau * fs_top)) : 1.0;

    const auto ramp = static_cast<std::uint32_t>(kSmoothSeconds * sample_rate);
    drive_s_.set_ramp_samples(ramp);
    makeup_s_.set_ramp_samples(ramp);
    bias_s_.set_ramp_samples(ramp);
    prepared_ = true;
    update_targets();
    nonfinite_resets_ = 0;
    reset();
    return true;
}

void ValveStage::reset() noexcept SONORA_RT {
    drive_s_.reset(drive_s_.target());
    makeup_s_.reset(makeup_s_.target());
    bias_s_.reset(bias_s_.target());
    if (!prepared_) return;
    os_.reset();
    if (cfg_.kind == ValveKind::Triode) triode_.reset();
    player_.reset(bias_s_.current());
    dc_x1_ = dc_y1_ = 0.0;
    sag_env_ = 0.0;
}

void ValveStage::set_drive_db(double db) noexcept SONORA_RT {
    if (!std::isfinite(db)) return;
    drive_db_ = clamp(db, -kMaxDriveDb, kMaxDriveDb);
    update_targets();
}

void ValveStage::set_bias(double bias) noexcept SONORA_RT {
    if (!std::isfinite(bias)) return;
    bias_ = clamp(bias, -1.0, 1.0);
    update_targets();
}

void ValveStage::set_reference_level_dbfs(double dbfs) noexcept SONORA_RT {
    if (!std::isfinite(dbfs)) return;
    ref_dbfs_ = clamp(dbfs, -60.0, 0.0);
    update_targets();
}

void ValveStage::set_auto_level(bool on) noexcept SONORA_RT {
    auto_level_ = on;
    update_targets();
}

double ValveStage::makeup_for(double drive_db, double bias_v) const noexcept SONORA_RT {
    if (!curve_.built()) return 1.0;
    const double drive_lin = db_to_lin(drive_db);
    if (!circuit_rms_.empty()) {
        // The triode circuit: its measured table (build_circuit_level).
        const double fixed = 1.0 / (volts_per_fs_ * drive_lin * circuit_gain_);
        if (!auto_level_) return clamp(fixed, 1e-4, 1e4);
        const double u = clamp(drive_db + kMaxDriveDb, 0.0, 2.0 * kMaxDriveDb);
        std::size_t k = static_cast<std::size_t>(u);
        if (k + 1 >= circuit_rms_.size()) k = circuit_rms_.size() - 2;
        const double t = u - static_cast<double>(k);
        // Interpolated in dB: the RMS is near-exponential in drive.
        const double lo = std::log(circuit_rms_[k] + 1e-30), hi = std::log(circuit_rms_[k + 1] + 1e-30);
        const double out = std::exp(lo + t * (hi - lo));
        if (!(out > 1e-12)) return clamp(fixed, 1e-4, 1e4);
        return clamp(db_to_lin(ref_dbfs_) / std::sqrt(2.0) / out, 1e-4, 1e4);
    }
    double fixed = 1.0;
    const double s = curve_.slope(bias_v);
    if (std::fabs(s) > 1e-9) fixed = 1.0 / (volts_per_fs_ * drive_lin * s);
    if (!auto_level_) return clamp(fixed, 1e-4, 1e4);
    // The RMS of the reference sine through the static curve, its DC
    // removed as the blocker will remove it. 64 phases of a sine are exact
    // for the first 31 harmonics, plenty for a level.
    constexpr int kPhases = 64;
    const double a = kReferenceGridV * drive_lin;
    double sum = 0.0, sum2 = 0.0;
    for (int k = 0; k < kPhases; ++k) {
        const double y = curve_.eval(bias_v + a * std::sin(kTwoPi * k / kPhases));
        sum += y;
        sum2 += y * y;
    }
    const double mean = sum / kPhases;
    const double var = sum2 / kPhases - mean * mean;
    if (!(var > 1e-24)) return clamp(fixed, 1e-4, 1e4);
    const double ref_rms = db_to_lin(ref_dbfs_) / std::sqrt(2.0);
    return clamp(ref_rms / std::sqrt(var), 1e-4, 1e4);
}

void ValveStage::update_targets() noexcept SONORA_RT {
    volts_per_fs_ = kReferenceGridV / db_to_lin(ref_dbfs_);
    const double bias_v = bias_ * kBiasRangeV;
    drive_s_.set_target(volts_per_fs_ * db_to_lin(drive_db_));
    bias_s_.set_target(bias_v);
    // The triode circuit ignores bias (valve() below), so its makeup must
    // too: a makeup read at a shifted bias would change the level while
    // the valve does not change (review of PR #1250, B1).
    const bool bias_heard = !(cfg_.kind == ValveKind::Triode && cfg_.solver == ValveSolver::Circuit);
    makeup_s_.set_target(makeup_for(drive_db_, bias_heard ? bias_v : 0.0));
}

double ValveStage::valve(double vin, double bias_v) noexcept SONORA_RT {
    // Every path is non-inverting and 0 at rest for the bias in use, so a
    // bias change moves the curve, not the output's DC.
    if (cfg_.solver == ValveSolver::Curve) return player_.process(vin + bias_v) - curve_.eval(bias_v);
    if (cfg_.kind == ValveKind::Pentode) return -pentode_.tick(vin + bias_v) - curve_.eval(bias_v);
    // The triode circuit sets its own bias with its cathode resistor, and
    // its input capacitor would block a grid offset anyway: bias is the
    // static paths' (valve_stage.h, ADR-0357).
    return -triode_.tick(vin);
}

double ValveStage::dc_block(double v) noexcept SONORA_RT {
    const double y = v - dc_x1_ + dc_r_ * dc_y1_;
    dc_x1_ = v;
    dc_y1_ = y;
    return y;
}

double ValveStage::sag(double v) noexcept SONORA_RT {
    sag_env_ += sag_a_ * (std::fabs(v) - sag_env_);
    double ratio = 1.0 - sag_k_ * sag_env_;
    if (ratio < 0.5) ratio = 0.5;
    return v * ratio;
}

void ValveStage::run_top_rate(double* top, std::uint32_t n) noexcept SONORA_RT {
    const bool sagging = cfg_.supply_sag;
    for (std::uint32_t i = 0; i < n; ++i) {
        const double g = gain_[i], b = bias_v_[i];
        double* t = top + static_cast<std::size_t>(i) * factor_;
        for (std::uint32_t j = 0; j < factor_; ++j) {
            double y = dc_block(valve(t[j] * g, b));
            if (sagging) y = sag(y);
            t[j] = y;
        }
    }
}

void ValveStage::process(float* io, std::uint32_t n) noexcept SONORA_RT {
    if (!prepared_) return;
    const DenormalGuard guard;
    while (n > 0) {
        const std::uint32_t m = n < max_block_ ? n : max_block_;
        bool finite = true;
        for (std::uint32_t i = 0; i < m; ++i) finite = finite && std::isfinite(io[i]);
        if (!finite) {
            // A NaN or Inf in a recursive state never leaves it: start
            // the stage again from rest and send silence for this block.
            reset();
            ++nonfinite_resets_;
            for (std::uint32_t i = 0; i < m; ++i) io[i] = 0.0f;
        } else {
            for (std::uint32_t i = 0; i < m; ++i) {
                gain_[i] = drive_s_.next();
                bias_v_[i] = bias_s_.next();
            }
            run_top_rate(os_.up(0, io, m), m);
            os_.down(0, io, m);
            for (std::uint32_t i = 0; i < m; ++i) {
                double y = static_cast<double>(io[i]) * makeup_s_.next();
                if (!std::isfinite(y)) y = 0.0;
                io[i] = static_cast<float>(clamp(y, -kMaxOutput, kMaxOutput));
            }
        }
        io += m;
        n -= m;
    }
}

}  // namespace sonora::dsp
