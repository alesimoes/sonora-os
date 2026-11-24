// SPDX-License-Identifier: GPL-3.0-or-later
//
// The nine Seat features (ADR-0312 §2), measured on a vocal, the bed it sits
// in, the returns of its sends and, when ducking is proposed, the bed before
// the ducking. Definitions, each one a choice the plan left open:
//
//   vocal_to_bed_lu   median over voiced frames of the vocal's short-term
//                     loudness (BS.1770 K-weighting, 3 s window) minus the
//                     bed's; before the 3 s window is full the frames are not
//                     used (momentary instead when the region is too short).
//   level_iqr_lu      inter-quartile range of the vocal's 400 ms loudness over
//                     voiced frames: 3 s windows average a phrase's dynamics
//                     away, 400 ms keeps them.
//   masking_loss_db   per voiced frame and ERB band across 1-5 kHz, the
//                     vocal's loudness alone against its partial loudness
//                     with the bed present, in dB. Excitation is the band's
//                     power (no spreading), loudness is power^0.2, and the
//                     partial loudness is the excess of the sum over the
//                     masker's: (E_v + E_b)^a - E_b^a, the form of Moore and
//                     Glasberg's partial loudness without its threshold terms
//                     (B. C. J. Moore, B. R. Glasberg, T. Baer, "A model for
//                     the prediction of thresholds, loudness and partial
//                     loudness", J. Audio Eng. Soc. 45(4), 1997). 4 dB is
//                     met at roughly 10 dB of vocal over bed in the band;
//                     the owner's listening retunes it (plan §8).
//   tonal_rms_db      RMS over 21 third-octave bands of (vocal long-term level
//                     - target curve), the mean of the difference removed
//                     (level is not tone).
//   sibilance_db      98th percentile over median of the 5-10 kHz power on the
//                     sibilant frames of the raw vocal.
//   crest_db          peak over RMS of the voiced samples.
//   direct_to_reverb  vocal energy over the returns' energy on voiced frames.
//   reverb_rt60_s     given by the caller (measured from the reverb's own
//                     impulse response; reverb_measure.h).
//   ducking_db        bed energy before over after the ducking, voiced frames.
//
// The voiced and sibilant frame sets come from the RAW vocal, once, so a
// candidate chain is judged on the same frames as the starting point.
// Offline only; allocates.
#pragma once

#include <array>
#include <string>
#include <vector>

#include "seat_spectrum.h"
#include "sonora/analyze/vocal_seat_features.h"
#include "sonora/dsp/loudness.h"

namespace sonora::analyze::vocalglue {

// The long-term spectrum a vocal is judged against, dB per third-octave band;
// only its shape counts.
struct SeatTarget {
    std::array<double, kThirdBands> third_db{};
    bool from_reference = false;
};

// A neutral vocal curve: the speech long-term average spectrum's shape
// (D. Byrne et al., "An international comparison of long-term average speech
// spectra", J. Acoust. Soc. Am. 96(4), 1994) rounded to a few corner points:
// a rise to 400 Hz, flat to 800 Hz, then about -5 dB per octave. A reference
// replaces it.
SeatTarget builtin_seat_target();
// The same curve at any frequency, dB (a test builds a voice from it).
double builtin_seat_curve_db(double hz);

// The long-term spectrum of a reference vocal (already isolated by the
// caller), over its frames within 30 dB of its loudest.
bool reference_seat_target(const std::vector<float>& reference, double rate, SeatTarget& out, std::string& error);

struct SeatSignals {
    const std::vector<float>* vocal = nullptr;
    const std::vector<float>* bed = nullptr;
    const std::vector<float>* returns = nullptr;       // the sends' sum; null: no send
    const std::vector<float>* bed_unducked = nullptr;  // null: no ducking
    double rt60_s = -1.0;                              // < 0: not measured
};

class SeatMeter {
public:
    // `raw_vocal` fixes the voiced and sibilant frames. False, with `error`,
    // when the region is shorter than 4 s of audio or holds no voice.
    bool prepare(double rate, const std::vector<float>& raw_vocal, const SeatTarget& target, std::string& error);

    bool measure(const SeatSignals& s, VocalSeatFeatures& out, std::string& error);

    // The vocal's long-term level against the target in each third-octave band,
    // dB, the mean removed: what a tonal bell would have to undo. False when the
    // vocal is not the length the meter was prepared on.
    bool tonal_deviation(const std::vector<float>& vocal, std::array<double, kThirdBands>& dev);

    double voiced_rms_db() const { return voiced_rms_db_; }
    std::size_t voiced_frames() const { return voiced_count_; }
    std::size_t sibilant_frames() const { return sibilant_count_; }

private:
    void deviation_of(const std::array<double, kThirdBands>& mean, std::size_t used,
                      std::array<double, kThirdBands>& dev) const;
    void loudness(const std::vector<float>& x, std::vector<double>& short_term, std::vector<double>& momentary);

    double rate_ = 48000.0;
    SeatTarget target_;
    BandAnalyzer analyzer_;
    dsp::LoudnessMeter meter_;
    std::size_t n_samples_ = 0;
    std::size_t frames_ = 0;
    std::vector<char> voiced_, sibilant_;
    std::size_t voiced_count_ = 0, sibilant_count_ = 0;
    double voiced_rms_db_ = -120.0;
    BandFrames vocal_bands_, bed_bands_;
    std::vector<double> v_st_, v_mom_, b_st_, b_mom_;
};

}  // namespace sonora::analyze::vocalglue
