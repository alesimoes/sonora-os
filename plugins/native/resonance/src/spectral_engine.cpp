// SPDX-License-Identifier: GPL-3.0-or-later
#include "spectral_engine.h"

#include <algorithm>
#include <cmath>

#include "sonora/dsp/math.h"

namespace sonora::native::resonance {

namespace {
// 43 ms at 48 kHz: 23 Hz a bin, and a cymbal's stroke is still resolved in
// time. Other rates take the power of two nearest that time.
constexpr std::uint32_t kBaseSize = 2048;
constexpr double kBaseRate = 48000.0;
// Power per bin of about -100 dBFS broadband noise: under it nothing is
// judged, so dither and an amplifier's idle hiss are left alone.
constexpr double kFloorPerSize = 5e-11;
}  // namespace

bool SpectralEngine::prepare(double rate, std::uint32_t channels) {
    if (channels == 0 || channels > 2) return false;
    channels_ = channels;
    size_ = kBaseSize;
    while (size_ < 0.75 * kBaseSize * rate / kBaseRate && size_ < (1u << 16)) size_ *= 2;
    hop_ = size_ / 4;
    mask_ = 2ull * size_ - 1;
    for (std::uint32_t c = 0; c < 2; ++c) {
        in_[c].assign(2 * static_cast<std::size_t>(size_), 0.0);
        out_[c].assign(2 * static_cast<std::size_t>(size_), 0.0);
        curve_[c].assign(kCurvePoints, 0.0f);
    }
    window_.assign(size_, 0.0);
    // The root of the periodic Hann window is a half sine.
    for (std::uint32_t i = 0; i < size_; ++i) window_[i] = std::sin(dsp::kPi * i / size_);
    spec_.assign(size_, {});
    if (!fft_.prepare(size_)) return false;
    std::uint32_t log2_size = 0;
    while ((1u << log2_size) < size_) ++log2_size;
    fft_units_ = size_ + (size_ / 2) * log2_size;  // SlicedFft::step's units

    if (!map_.prepare(rate, size_)) return false;
    const double average = dsp::time_constant_coeff(kAverageSeconds, rate / hop_);
    for (Detector& d : lane_) d.prepare(map_, average, kFloorPerSize * size_);
    curve_at_.assign(kCurvePoints, {});
    for (std::uint32_t i = 0; i < kCurvePoints; ++i)
        curve_at_[i] = map_.at_hz(20.0 * std::pow(1000.0, static_cast<double>(i) / (kCurvePoints - 1)));

    total_ = 0;
    for (Stage s = Stage::Load; s != Stage::Idle; s = static_cast<Stage>(static_cast<int>(s) + 1))
        total_ += static_cast<std::uint64_t>(extent(s).count) * extent(s).cost;
    reset();
    return true;
}

void SpectralEngine::reset() noexcept {
    for (std::uint32_t c = 0; c < 2; ++c) {
        std::fill(in_[c].begin(), in_[c].end(), 0.0);
        std::fill(out_[c].begin(), out_[c].end(), 0.0);
        std::fill(curve_[c].begin(), curve_[c].end(), 0.0f);
        lane_[c].reset();
    }
    pos_ = 0;
    now_ = FrameSettings{};
    stage_ = Stage::Idle;
    item_ = 0;
    done_ = 0;
    deepest_ = 0.0;
    deepest_db_ = 0.0f;
    side_shown_ = false;
    fresh_ = true;  // the panel's curve goes back to flat
}

// The costs are the rough weight of an item in FFT butterflies: they only
// spread the load, the result does not depend on them.
SpectralEngine::Extent SpectralEngine::extent(Stage s) const noexcept {
    switch (s) {
        case Stage::Load: return {size_, 1};
        case Stage::Forward:
        case Stage::Inverse: return {fft_units_, 1};
        case Stage::Power: return {map_.bands(), 24};
        case Stage::Sum: return {map_.bands(), 1};
        case Stage::Decide: return {map_.bands(), 40};
        case Stage::Curve: return {kCurvePoints, 2};
        case Stage::Apply: return {size_ / 2 + 1, 5};
        case Stage::Overlap: return {size_, 1};
        case Stage::Idle: break;
    }
    return {0, 1};
}

void SpectralEngine::push(const float* const* in, float* const* out, std::uint32_t offset,
                          std::uint32_t n) noexcept {
    // Unsigned wrap-around is what a ring wants: before the first `latency`
    // samples this reads slots nothing was written to, which are zero.
    const std::uint64_t behind = pos_ - latency();
    for (std::uint32_t c = 0; c < channels_; ++c) {
        const float* src = in[c] + offset;
        float* dst = out[c] + offset;
        for (std::uint32_t i = 0; i < n; ++i) {
            in_[c][(pos_ + i) & mask_] = src[i];
            double& done = out_[c][(behind + i) & mask_];
            dst[i] = static_cast<float>(done);
            done = 0.0;
        }
    }
    pos_ += n;
    if (stage_ == Stage::Idle) return;
    const std::uint32_t into_hop = static_cast<std::uint32_t>(pos_ & (hop_ - 1));
    advance_to(into_hop == 0 ? total_ : total_ * into_hop / hop_);
}

void SpectralEngine::take_frame(const FrameSettings& s) noexcept {
    // The last push of the hop finished the frame before this one.
    const bool was_linked = now_.mode == kLinked, linked = s.mode == kLinked;
    if (was_linked != linked) {
        // Left and right became mid and side, or back: other signals, whose
        // averages and cuts do not carry over.
        for (Detector& d : lane_) d.reset();
    }
    now_ = s;
    frame_start_ = pos_ - size_;
    done_ = 0;
    deepest_ = 0.0;
    enter(Stage::Load);
}

void SpectralEngine::enter(Stage s) noexcept {
    stage_ = s;
    item_ = 0;
    if (s == Stage::Forward || s == Stage::Inverse) fft_.begin();
    if (s == Stage::Apply) {
        side_shown_ = now_.mode != kLinked;
        deepest_db_ = static_cast<float>(deepest_);
        fresh_ = true;
    }
}

void SpectralEngine::advance_to(std::uint64_t units) noexcept {
    while (done_ < units && stage_ != Stage::Idle) {
        const Extent e = extent(stage_);
        const std::uint64_t wanted = (units - done_ + e.cost - 1) / e.cost;
        const std::uint32_t left = e.count - item_;
        const std::uint32_t n = wanted < left ? static_cast<std::uint32_t>(wanted) : left;
        run(stage_, item_, n);
        item_ += n;
        done_ += static_cast<std::uint64_t>(n) * e.cost;
        if (item_ == e.count) enter(static_cast<Stage>(static_cast<int>(stage_) + 1));
    }
}

void SpectralEngine::run(Stage s, std::uint32_t from, std::uint32_t count) noexcept {
    const std::uint32_t end = from + count;
    switch (s) {
        case Stage::Load: load(from, count); break;
        case Stage::Forward:
        case Stage::Inverse: fft_.step(spec_.data(), count); break;
        case Stage::Power:
            for (std::uint32_t b = from; b < end; ++b) power(b);
            break;
        case Stage::Sum:
            for (Detector& d : lane_) d.sum(from, count);
            break;
        case Stage::Decide:
            for (std::uint32_t b = from; b < end; ++b) decide(b);
            break;
        case Stage::Curve:
            for (std::uint32_t p = from; p < end; ++p) draw(p);
            break;
        case Stage::Apply:
            for (std::uint32_t k = from; k < end; ++k) apply(k);
            break;
        case Stage::Overlap: overlap(from, count); break;
        case Stage::Idle: break;
    }
}

void SpectralEngine::load(std::uint32_t from, std::uint32_t count) noexcept {
    const bool linked = now_.mode == kLinked;
    for (std::uint32_t i = from; i < from + count; ++i) {
        const std::uint64_t at = (frame_start_ + i) & mask_;
        const double l = in_[0][at], r = channels_ == 2 ? in_[1][at] : 0.0;
        const double a = linked ? l : 0.5 * (l + r), b = linked ? r : 0.5 * (l - r);
        spec_[i] = {window_[i] * a, window_[i] * b};
    }
}

// The mean power per bin of one band, of each lane.
void SpectralEngine::power(std::uint32_t band) noexcept {
    double first = 0.0, second = 0.0;
    for (std::uint32_t k = map_.first_bin(band); k < map_.end_bin(band); ++k) {
        const std::complex<double> p = spec_[k], q = spec_[size_ - k];
        if (now_.mode == kLinked) {
            // |A|^2 + |B|^2 of the two channels, without separating them.
            first += 0.5 * (p.real() * p.real() + p.imag() * p.imag() + q.real() * q.real() + q.imag() * q.imag());
            continue;
        }
        const double ar = p.real() + q.real(), ai = p.imag() - q.imag();
        const double br = p.real() - q.real(), bi = p.imag() + q.imag();
        first += 0.25 * (ar * ar + ai * ai);
        second += 0.25 * (br * br + bi * bi);
    }
    lane_[0].accept(band, first * map_.per_bin(band));
    lane_[1].accept(band, second * map_.per_bin(band));
}

void SpectralEngine::decide(std::uint32_t band) noexcept {
    // A lane the mode leaves alone keeps listening, and lets its cuts go.
    DetectorSettings s = now_.detector;
    const double depth = s.depth;
    s.depth = now_.mode == kSideOnly ? 0.0 : depth;
    lane_[0].decide(band, s);
    s.depth = now_.mode == kMidSide || now_.mode == kSideOnly ? depth : 0.0;
    lane_[1].decide(band, s);
    deepest_ = std::max(deepest_, std::max(lane_[0].cut_db()[band], lane_[1].cut_db()[band]));
}

void SpectralEngine::draw(std::uint32_t point) noexcept {
    for (std::uint32_t c = 0; c < 2; ++c) {
        const double cut = BandMap::read(lane_[c].cut_db(), curve_at_[point]);
        curve_[c][point] = static_cast<float>(0.0 - cut);
    }
}

double SpectralEngine::lane_gain(std::uint32_t lane, const Between& at) const noexcept {
    const double removed = now_.mix * (1.0 - BandMap::read(lane_[lane].gain(), at));
    return now_.delta ? removed : 1.0 - removed;
}

// With Z = A + jB (A and B the spectra of the two real signals), the spectrum
// of ga A + j gb B is s Z[k] + d conj Z[N - k], s and d half the sum and half
// the difference of the gains. Stored conjugated: a forward transform of the
// conjugate is the conjugate of the inverse one.
void SpectralEngine::apply(std::uint32_t bin) noexcept {
    const Between& at = map_.at_bin(bin);
    const double ga = lane_gain(0, at);
    const double gb = now_.mode == kLinked ? ga : lane_gain(1, at);
    const double s = 0.5 * (ga + gb), d = 0.5 * (ga - gb);
    const std::uint32_t mirror = (size_ - bin) & (size_ - 1);
    const std::complex<double> p = spec_[bin], q = spec_[mirror];
    spec_[bin] = {s * p.real() + d * q.real(), -(s * p.imag() - d * q.imag())};
    if (mirror != bin) spec_[mirror] = {s * q.real() + d * p.real(), -(s * q.imag() - d * p.imag())};
}

void SpectralEngine::overlap(std::uint32_t from, std::uint32_t count) noexcept {
    // The squared windows of four overlapping frames sum to 2.
    const double scale = 0.5 / size_;
    const bool linked = now_.mode == kLinked;
    for (std::uint32_t i = from; i < from + count; ++i) {
        const std::uint64_t at = (frame_start_ + i) & mask_;
        const double g = scale * window_[i];
        const double a = g * spec_[i].real(), b = -g * spec_[i].imag();
        out_[0][at] += linked ? a : a + b;
        out_[1][at] += linked ? b : a - b;
    }
}

}  // namespace sonora::native::resonance
