// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Loudness' Reference view (ADR-0419): every definition of a balance
// curve, in one place, so the engine's live spectra, the interface's
// references and the tests cannot differ.
//
// A curve is kCurvePoints values on a 1/12-octave grid. A point is the power
// |L|^2 + |R|^2 (never of a mono sum: hard-panned and out-of-phase material
// would vanish) in the 1/3 octave around it, linear, where a full-scale sine
// on one side is 0.5. Pink noise is flat.
//
// Neutral, standard C++17, no I/O, no threads. It allocates in prepare()
// only, but it is analysis: nothing here is called on the audio thread.
#pragma once

#include <array>
#include <complex>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "sonora/dsp/fft.h"

namespace sonora::spectral_match {

constexpr std::size_t kCurvePoints = 109;
constexpr double kCurveLowHz = 30.0;
constexpr double kCurvePointsPerOctave = 12.0;
constexpr std::uint32_t kCurveFft = 16384;   // Hann
constexpr std::uint32_t kCurveHop = kCurveFft / 2;
constexpr double kCurveGateDbfs = -70.0;     // a quieter window counts for nothing
constexpr double kCurveFloorDb = -200.0;     // what no power reads

using Curve = std::array<double, kCurvePoints>;

double curve_hz(std::size_t point);

// Linear power to dB, floored at kCurveFloorDb.
Curve curve_db(const Curve& power);

// Averages the spectra of `slots` stereo signals over the same windows: a
// window is gated once, for all of them, on the sum of the slots set_gate()
// names, so shares compare like with like. One slot is a reference file.
class CurveAverager {
public:
    // False for no slot, or a rate whose half the last band passes (under
    // about 34.5 kHz): it would read as missing treble.
    bool prepare(double sample_rate, std::uint32_t slots);
    // Slots [first, first + count) are summed, sample by sample, to decide.
    // Default: slot 0. False, changing nothing, for slots there are not.
    bool set_gate(std::uint32_t first, std::uint32_t count);

    // `planes`: 2 per slot, left then right, slot 0 first, for the first
    // `slots` slots; one not given is silence. All of `frames` is taken.
    void push(const float* const* planes, std::uint32_t slots, std::size_t frames);
    // What comes next does not follow what came before (a stop, a lost
    // block): the window begun is dropped, the averages stay.
    void break_stream();
    void reset();

    std::uint32_t slot_count() const { return slots_; }
    std::uint64_t windows() const { return windows_; }
    // The mean power over windows(); zeros before the first.
    Curve mean(std::uint32_t slot) const;

private:
    // A band's edges in FFT lines, fractional: line k covers k - 1/2 to
    // k + 1/2, so narrow low bands take part of a line and stay level.
    struct Band {
        std::uint32_t lo = 0, hi = 0;    // whole lines below each edge
        double lo_part = 0.0, hi_part = 0.0;
    };
    float* plane(std::uint32_t slot, std::uint32_t side) {
        return history_.data() + (std::size_t{slot} * 2 + side) * kCurveFft;
    }
    bool audible();
    void take_window();
    void add_spectrum(std::uint32_t slot);

    dsp::Fft fft_;
    std::uint32_t slots_ = 0;
    std::uint32_t gate_first_ = 0;
    std::uint32_t gate_count_ = 1;
    std::uint32_t filled_ = 0;
    std::uint64_t windows_ = 0;
    std::vector<float> history_;                 // slots x 2 x kCurveFft
    std::vector<double> window_;
    std::vector<std::complex<double>> work_;
    std::vector<double> below_;                  // power of the lines under each
    std::array<Band, kCurvePoints> bands_{};
    std::vector<Curve> sums_;
};

// The level a curve in dB is matched by: its median over 150 Hz to 5 kHz.
double match_level_db(const Curve& db);

// Songs of equal weight: each less its own match level, then the mean of the
// dB values. All zeros for none.
Curve average_references(const std::vector<Curve>& db);

struct Difference {
    Curve db{};               // mix minus reference, level matched
    double matched_db = 0.0;  // the median taken off: how much louder the mix reads
};
Difference difference(const Curve& mix_db, const Curve& reference_db);

constexpr double kRegionDb = 1.5;
constexpr std::size_t kRegionMinPoints = 2;
constexpr std::size_t kMaxRegions = 8;

// Neighbouring points all in excess, or all missing, by kRegionDb or more.
struct Region {
    std::size_t first = 0, last = 0;   // points, both in it
    std::size_t peak = 0;              // where it is labelled
    double peak_db = 0.0;              // negative: missing
};
// The kMaxRegions with the largest peaks, in order of frequency.
std::vector<Region> find_regions(const Curve& difference_db);

constexpr double kOwnerShare = 0.40;
// Who holds most of a region: one source, or two when the first holds less
// than kOwnerShare. Who occupies the band, not proof of who caused it.
struct Owners {
    int first = -1, second = -1;   // indices into `power`; -1: none
    double first_share = 0.0, second_share = 0.0;
};
Owners region_owners(const Region& region, const std::vector<Curve>& power);

// Each source's part of the sources' sum at each point, 0..1; zeros where
// none has any.
std::vector<Curve> shares(const std::vector<Curve>& power);
// The `count` sources with the largest mean share, largest first.
std::vector<std::size_t> largest_sources(const std::vector<Curve>& share, std::size_t count);

}  // namespace sonora::spectral_match
