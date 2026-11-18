// SPDX-License-Identifier: GPL-3.0-or-later
//
// Evaluating a ResponseModel onto the telemetry curves (ADR-0272 decision
// 2). The host's control thread (or, for an in-process native, the engine's)
// calls publish_response() whenever the parameter generation changes: curve
// slot 0 gets the whole response, slot 1 the selected band. process() never
// computes a curve.
//
// The axes are fixed so that a curve needs no descriptor to be drawn:
// - Frequency: kResponsePoints log-spaced points, 20 Hz to 20 kHz, in dB;
// - Transfer: kResponsePoints input levels evenly spaced, -60 to 0 dB;
// - Harmonics: the transfer curve in slot 0 and the 7 harmonics (2..8) in
//   slot 1;
// - Shape: one period of the modulation, left channel in slot 0, right in
//   slot 1;
// - Decay: 0 to kDecaySeconds, left in slot 0, right in slot 1.
// Stack arrays only; nothing allocates.
#pragma once

#include <cmath>
#include <cstdint>

#include "sonora/native/response.h"
#include "sonora/native/telemetry.h"

namespace sonora::native {

inline constexpr std::uint32_t kResponsePoints = plugin::kMaxCurvePoints;
inline constexpr float kResponseMinHz = 20.0f;
inline constexpr float kResponseMaxHz = 20000.0f;
inline constexpr float kTransferMinDb = -60.0f;
inline constexpr float kTransferMaxDb = 0.0f;
inline constexpr std::uint32_t kCurveSum = 0;
inline constexpr std::uint32_t kCurveBand = 1;
static_assert(static_cast<std::uint32_t>(NodeKind::Ceiling) == plugin::kLastTelemetryNodeKind,
              "NodeKind and TelemetryNodeKind share their numbers");

// n >= 2 points from lo to hi, evenly spaced in log (log_axis) or linearly.
inline void response_axis(float* x, std::uint32_t n, float lo, float hi, bool log_axis) noexcept {
    if (n == 0) return;
    if (n == 1) {
        x[0] = lo;
        return;
    }
    const double a = log_axis ? std::log(double(lo)) : double(lo);
    const double b = log_axis ? std::log(double(hi)) : double(hi);
    for (std::uint32_t i = 0; i < n; ++i) {
        const double t = a + (b - a) * double(i) / double(n - 1);
        x[i] = static_cast<float>(log_axis ? std::exp(t) : t);
    }
}

// Fills `sum` and, when `band` >= 0, `band_curve` (kResponsePoints each)
// for the model's kind (the second curve for the kinds that publish two:
// `band_curve` is then the harmonics, the right channel, or the selected
// band). Returns false for a kind with no curve (None).
// `band_points` is how many of band_curve's values are valid (0: none).
inline bool evaluate_response(const ResponseModel& model, const ParamSnapshot& p, double sample_rate,
                              int band, float* sum, float* band_curve,
                              std::uint32_t* band_points = nullptr) noexcept {
    std::uint32_t second = 0;
    if (band_points == nullptr) band_points = &second;
    *band_points = 0;
    float x[kResponsePoints];
    switch (model.kind()) {
        case ResponseKind::Frequency:
            response_axis(x, kResponsePoints, kResponseMinHz, kResponseMaxHz, true);
            model.frequency(p, sample_rate, x, sum, kResponsePoints, -1);
            if (band >= 0 && band_curve != nullptr)
                model.frequency(p, sample_rate, x, band_curve, kResponsePoints, band);
            *band_points = band >= 0 && band_curve != nullptr ? kResponsePoints : 0;
            return true;
        case ResponseKind::Transfer:
            response_axis(x, kResponsePoints, kTransferMinDb, kTransferMaxDb, false);
            model.transfer(p, x, sum, kResponsePoints);
            return true;
        case ResponseKind::Harmonics:
            response_axis(x, kResponsePoints, kTransferMinDb, kTransferMaxDb, false);
            model.transfer(p, x, sum, kResponsePoints);
            if (band_curve != nullptr) {
                model.harmonics(p, band_curve, kHarmonicsCount);
                *band_points = kHarmonicsCount;
            }
            return true;
        case ResponseKind::Shape:
            model.shape(p, 0, sum, kResponsePoints);
            if (band_curve != nullptr) {
                model.shape(p, 1, band_curve, kResponsePoints);
                *band_points = kResponsePoints;
            }
            return true;
        case ResponseKind::Decay:
            model.decay(p, 0, sum, kResponsePoints);
            if (band_curve != nullptr) {
                model.decay(p, 1, band_curve, kResponsePoints);
                *band_points = kResponsePoints;
            }
            return true;
        default:
            return false;
    }
}

// The model's drag handles into the telemetry block, so an editor learns
// which parameters a node drives from the plugin, never from key names.
inline void publish_nodes(const ResponseModel& model, const ParamSnapshot& p, Telemetry& telemetry) noexcept {
    GraphNode g[plugin::kMaxTelemetryNodes];
    plugin::TelemetryNode t[plugin::kMaxTelemetryNodes];
    std::uint32_t n = model.nodes(p, g, plugin::kMaxTelemetryNodes);
    if (n > plugin::kMaxTelemetryNodes) n = plugin::kMaxTelemetryNodes;
    for (std::uint32_t i = 0; i < n; ++i) {
        t[i].kind = static_cast<std::uint32_t>(g[i].kind);
        t[i].band = g[i].band;
        t[i].x_param = g[i].x_param;
        t[i].y_param = g[i].y_param;
        t[i].q_param = g[i].wheel_param;
        t[i].on_param = g[i].bypass_param;
        t[i].active = g[i].active ? 1u : 0u;
        t[i].x = g[i].x;
        t[i].y = g[i].y;
    }
    telemetry.nodes(t, n);
}

// Evaluates and publishes: curve 0 the sum, curve 1 the selected band (or
// nothing when `band` < 0), and the nodes. The caller is the curves' one writer (the
// processor's process() must then publish no curve).
inline bool publish_response(const ResponseModel& model, const ParamSnapshot& p, double sample_rate,
                             int band, Telemetry& telemetry) noexcept {
    float sum[kResponsePoints];
    float one[kResponsePoints];
    std::uint32_t one_points = 0;
    if (!evaluate_response(model, p, sample_rate, band, sum, one, &one_points)) return false;
    telemetry.host_curve(kCurveSum, sum, kResponsePoints);
    // Slot 1 is always written, so a stale band, harmonics or right-channel
    // curve is cleared when there is none now.
    telemetry.host_curve(kCurveBand, one, one_points);
    publish_nodes(model, p, telemetry);
    return true;
}

}  // namespace sonora::native
