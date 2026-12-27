// SPDX-License-Identifier: GPL-3.0-or-later
//
// The audio path of AS Resonance (ADR-0397 sections 1 and 4): short-time
// Fourier analysis and weighted overlap-add with the square root of a Hann
// window on both sides (R. E. Crochiere, "A weighted overlap-add method of
// short-time Fourier analysis/synthesis", IEEE Trans. ASSP 28(1), 1980), a
// frame every quarter of a window. With unit gains it is the input, delayed.
//
// No callback carries a whole frame. A frame's work is cut into units and
// done in proportion to the samples that arrive, over the hop after it was
// taken; it costs one hop more latency and makes the load even. The order of
// the work and the moment a frame's settings are read depend on the sample
// count alone, so the output is the same for any host block size.
//
// The two channels go through one complex transform, as its real and its
// imaginary part, and are told apart by the conjugate symmetry (E. O.
// Brigham, "The Fast Fourier Transform and its Applications", 1988, 9-3).
#pragma once

#include <complex>
#include <cstdint>
#include <vector>

#include "band_map.h"
#include "detector.h"
#include "sonora/native/resonance.h"
#include "sonora/rt.h"
#include "sonora/tonaltrim/sliced_fft.h"

namespace sonora::native::resonance {

// What a frame is made with, read when the frame is taken.
struct FrameSettings {
    DetectorSettings detector;
    int mode = kLinked;
    double mix = 1.0;     // 0 .. 1
    bool delta = false;   // what is removed instead of what is left
};

class SpectralEngine {
public:
    // Allocates.
    bool prepare(double rate, std::uint32_t channels);
    void reset() noexcept SONORA_RT;

    std::uint32_t hop() const noexcept { return hop_; }
    std::uint32_t latency() const noexcept { return size_ + hop_; }
    // Samples until the next frame is taken (1 .. hop).
    std::uint32_t until_frame() const noexcept { return hop_ - static_cast<std::uint32_t>(pos_ & (hop_ - 1)); }

    // Takes n <= until_frame() samples per channel, gives the n that are
    // `latency()` older, and does n / hop of the pending frame's work.
    void push(const float* const* in, float* const* out, std::uint32_t offset, std::uint32_t n) noexcept SONORA_RT;
    // Takes the next frame; call when until_frame() is a whole hop again.
    void take_frame(const FrameSettings& s) noexcept SONORA_RT;

    // The last finished decision, for the panel.
    const float* curve(std::uint32_t lane) const noexcept { return curve_[lane].data(); }
    float deepest_cut_db() const noexcept { return deepest_db_; }
    bool side_shown() const noexcept { return side_shown_; }
    // True once after each new decision.
    bool consume_fresh() noexcept SONORA_RT {
        const bool f = fresh_;
        fresh_ = false;
        return f;
    }

    static constexpr double kAverageSeconds = 0.030;

private:
    enum class Stage : std::uint8_t { Load, Forward, Power, Sum, Decide, Curve, Apply, Inverse, Overlap, Idle };
    struct Extent {
        std::uint32_t count;  // items of the stage
        std::uint32_t cost;   // units an item is charged
    };
    Extent extent(Stage s) const noexcept;
    void advance_to(std::uint64_t units) noexcept SONORA_RT;
    void run(Stage s, std::uint32_t from, std::uint32_t count) noexcept SONORA_RT;
    void enter(Stage s) noexcept SONORA_RT;

    void load(std::uint32_t from, std::uint32_t count) noexcept SONORA_RT;
    void power(std::uint32_t band) noexcept SONORA_RT;
    void decide(std::uint32_t band) noexcept SONORA_RT;
    void draw(std::uint32_t point) noexcept SONORA_RT;
    void apply(std::uint32_t bin) noexcept SONORA_RT;
    void overlap(std::uint32_t from, std::uint32_t count) noexcept SONORA_RT;
    double lane_gain(std::uint32_t lane, const Between& at) const noexcept SONORA_RT;

    std::uint32_t channels_ = 0;
    std::uint32_t size_ = 0, hop_ = 0;
    std::uint64_t mask_ = 0;  // the rings hold two windows
    std::uint64_t pos_ = 0;   // samples taken since reset
    std::vector<double> in_[2], out_[2];
    std::vector<double> window_;
    std::vector<std::complex<double>> spec_;
    tonaltrim::SlicedFft fft_;
    std::uint32_t fft_units_ = 0;

    BandMap map_;
    Detector lane_[2];

    FrameSettings now_;
    std::uint64_t frame_start_ = 0;  // ring position (mod 2^64) of its first sample
    Stage stage_ = Stage::Idle;
    std::uint32_t item_ = 0;
    std::uint64_t done_ = 0, total_ = 0;  // units of the frame

    std::vector<Between> curve_at_;
    std::vector<float> curve_[2];
    double deepest_ = 0.0;
    float deepest_db_ = 0.0f;
    bool side_shown_ = false, fresh_ = false;
};

}  // namespace sonora::native::resonance
