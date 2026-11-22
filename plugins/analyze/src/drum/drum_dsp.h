// SPDX-License-Identifier: GPL-3.0-or-later
//
// Small analysis helpers of the drum pass (ADR-0325 §1): band filters, a
// power spectrum of a hit segment and the 1/12-octave grid. Offline only
// (sonora-analyze); allocates; never on an audio thread.
#pragma once

#include <cstddef>
#include <vector>

namespace sonora::analyze::drum {

constexpr double kRate = 48000.0;

// R. Bristow-Johnson's cookbook high-pass and low-pass (Butterworth Q), in
// series, applied forward and then backward so the result has no phase shift: an onset time
// read from a filtered copy is the onset of the original.
std::vector<float> bandpass_zero_phase(const std::vector<float>& x, double lo_hz, double hi_hz, double rate);

// A causal 2nd-order Butterworth high-pass: it has no pre-ringing, so the
// first sample of a hit in it is not earlier than the hit.
std::vector<float> causal_highpass(const std::vector<float>& x, double hz, double rate);

// Power spectrum of x[begin, begin + len) under a window that is 1 for the
// first `flat_ms` and then a half-Hann fade to 0 at the end: a drum's energy
// is at its start, and a symmetric window would throw the attack away.
// Zero-padded to `fft_size` (power of two >= len). Bins 0..fft_size/2. Samples
// past the end of x count as zero.
// `fade_in_ms` > 0 also ramps the start up: a window that begins in the middle
// of a sustained sine splatters it across the spectrum by an amount that
// depends on the sine's phase there, and a classifier must not read that.
std::vector<double> hit_power_spectrum(const std::vector<float>& x, std::size_t begin, std::size_t len,
                                       double flat_ms, std::size_t fft_size, double rate, double fade_in_ms = 0.0);

// Sum of the power in [lo, hi) Hz.
double band_power(const std::vector<double>& power, std::size_t fft_size, double rate, double lo_hz, double hi_hz);

double db10(double p);

// 1/12-octave bands from `low_hz`: mean power in the band (linear
// interpolation when a band is narrower than a bin), in dB.
std::vector<double> fine_bands_db(const std::vector<double>& power, std::size_t fft_size, double rate,
                                  double low_hz, int bands);

}  // namespace sonora::analyze::drum
