// SPDX-License-Identifier: GPL-3.0-or-later
//
// The fake of ADR-0272's response contract: one peaking band and a 4:1
// compressor, and a processor that applies the band's gain flat and feeds
// the spectrum tap. Slices B and C build against it before any real
// processor has a model; tests use it to pin the contract's behaviour.
//
// The band is the RBJ peaking biquad (R. Bristow-Johnson, "Cookbook
// formulae for audio EQ biquad filter coefficients"), evaluated at
// z = e^{jw}: the analytic curve a real EQ's model would return.
#pragma once

#include <cmath>
#include <complex>
#include <cstdint>

#include "sonora/native/processor.h"
#include "sonora/native/response.h"
#include "sonora/native/telemetry.h"

namespace sonora::native::fake {

// Parameter indices of the fake (0 is bypass, as in every table).
enum : std::uint32_t {
    kFreq = 1,
    kGain = 2,
    kQ = 3,
    kBandOn = 4,
    kThreshold = 5,
    kRatio = 6,
    kParamCount = 7,
};

class FakeResponseModel final : public ResponseModel {
public:
    explicit FakeResponseModel(ResponseKind kind) noexcept : kind_(kind) {}

    ResponseKind kind() const noexcept override { return kind_; }
    bool spectrum() const noexcept override { return kind_ == ResponseKind::Frequency; }
    std::uint32_t bands(const ParamSnapshot&) const noexcept override { return 1; }

    void frequency(const ParamSnapshot& p, double sample_rate, const float* hz, float* db, std::uint32_t n,
                   int band) const noexcept override {
        const bool on = p.get(kBandOn, 1.0f) >= 0.5f;
        // A model clamps to its table's ranges: the snapshot is a copy that
        // may be short or scribbled, and the curve must stay finite.
        const double f0 = std::fmax(10.0, double(p.get(kFreq, 1000.0f)));
        const double gain = on && band <= 0 ? std::fmax(-30.0, std::fmin(30.0, double(p.get(kGain, 0.0f)))) : 0.0;
        const double q = std::fmax(0.1, std::fmin(40.0, double(p.get(kQ, 1.0f))));
        const double fs = sample_rate > 0.0 ? sample_rate : 48000.0;
        const double pi = 3.14159265358979323846;
        const double a = std::pow(10.0, gain / 40.0);
        const double w0 = 2.0 * pi * std::fmin(f0, 0.49 * fs) / fs;
        const double alpha = std::sin(w0) / (2.0 * q);
        const double b0 = 1.0 + alpha * a, b1 = -2.0 * std::cos(w0), b2 = 1.0 - alpha * a;
        const double a0 = 1.0 + alpha / a, a1 = b1, a2 = 1.0 - alpha / a;
        for (std::uint32_t i = 0; i < n; ++i) {
            const double w = 2.0 * pi * double(hz[i]) / fs;
            const std::complex<double> z1 = std::polar(1.0, -w), z2 = z1 * z1;
            const double mag = std::abs((b0 + b1 * z1 + b2 * z2) / (a0 + a1 * z1 + a2 * z2));
            db[i] = static_cast<float>(20.0 * std::log10(std::fmax(mag, 1e-12)));
        }
    }

    // A hard knee: unity below the threshold, 1/ratio of the excess above.
    void transfer(const ParamSnapshot& p, const float* in_db, float* out_db,
                  std::uint32_t n) const noexcept override {
        const float t = p.get(kThreshold, -20.0f);
        const float r = std::fmax(1.0f, p.get(kRatio, 4.0f));
        for (std::uint32_t i = 0; i < n; ++i) {
            const float x = in_db[i];
            out_db[i] = x <= t ? x : t + (x - t) / r;
        }
    }

    std::uint32_t nodes(const ParamSnapshot& p, GraphNode* out, std::uint32_t max) const noexcept override {
        if (max == 0 || out == nullptr) return 0;
        GraphNode g;
        if (kind_ == ResponseKind::Frequency) {
            g.kind = NodeKind::Band;
            g.band = 0;
            g.x_param = kFreq;
            g.y_param = kGain;
            g.wheel_param = kQ;
            g.bypass_param = kBandOn;
            g.x = p.get(kFreq, 1000.0f);
            g.y = p.get(kGain, 0.0f);
            g.active = p.get(kBandOn, 1.0f) >= 0.5f;
        } else {
            g.kind = NodeKind::Threshold;
            g.x_param = kThreshold;
            g.wheel_param = kRatio;
            g.x = g.y = p.get(kThreshold, -20.0f);
        }
        out[0] = g;
        return 1;
    }

private:
    ResponseKind kind_;
};

// A processor with the fake model: flat gain at the band's level, and the
// spectrum tap the way a real EQ feeds it (input before, output after).
class FakeGraphProcessor final : public Processor {
public:
    FakeGraphProcessor() noexcept : model_(ResponseKind::Frequency) {
        for (float& v : values_) v = 0.0f;
        values_[kFreq] = 1000.0f;
        values_[kQ] = 1.0f;
        values_[kBandOn] = 1.0f;
        values_[kThreshold] = -20.0f;
        values_[kRatio] = 4.0f;
    }
    const Descriptor& descriptor() const noexcept override {
        static const Descriptor d{"org.sonora.test.fakegraph", "Fake Graph", "EQ", 1, nullptr, 0, 1, 2, false};
        return d;
    }
    bool prepare(double, std::uint32_t, std::uint32_t) override { return true; }
    void reset() noexcept override {}
    std::uint32_t latency() const noexcept override { return 0; }
    void process(const AudioBuffers& io, const ParamEvent*, std::uint32_t, const Transport&) noexcept
        SONORA_RT override {
        tel_.spectrum_pre(io.in, io.channels, io.frames);
        const float g = std::pow(10.0f, values_[kGain] / 20.0f);
        for (std::uint32_t c = 0; c < io.channels; ++c) {
            for (std::uint32_t i = 0; i < io.frames; ++i) io.out[c][i] = io.in[c][i] * g;
        }
        tel_.spectrum_post(io.out, io.channels, io.frames);
    }
    float param(std::uint32_t index) const noexcept override { return index < kParamCount ? values_[index] : 0.0f; }
    bool set_param(std::uint32_t index, float value) noexcept SONORA_RT override {
        if (index >= kParamCount || !std::isfinite(value)) return false;
        values_[index] = value;
        return true;
    }
    const ResponseModel* response() const noexcept override { return &model_; }
    Telemetry& telemetry() noexcept { return tel_; }

private:
    FakeResponseModel model_;
    float values_[kParamCount];
    Telemetry tel_{Telemetry::Deferred{}};
};

}  // namespace sonora::native::fake
