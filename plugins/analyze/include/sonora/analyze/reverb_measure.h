// SPDX-License-Identifier: GPL-3.0-or-later
//
// RT60 and pre-delay of a reference reverb, read from its impulse response
// (mixassist.reverb_delay.rest, ADR-0128). Offline, in sonora-analyze: it
// allocates and never runs on an audio thread.
//
// - RT60: Schroeder's backward integration of the squared response
//   (M. R. Schroeder, JASA 37(3), 1965), the noise floor (mean energy of the
//   last tenth of the file) subtracted and the integral cut where the
//   response meets it; a line fitted to the decay curve between -5 and
//   -25 dB (the T20 range of ISO 3382-1) and extrapolated to -60 dB.
// - Pre-delay: from the start of the file to the first sample within 20 dB
//   of the response's peak, so a quiet direct sound under a loud first
//   reflection reads as the reflection's time.
//
// The input is an impulse response (a recorded or exported sweep or click
// through the reference reverb). A finished song carries no impulse; this
// pass does not guess one out of music.
#pragma once

#include <cstddef>
#include <string>

namespace sonora::analyze {

struct ReverbMeasurement {
    double rt60_s = 0.0;
    double predelay_ms = 0.0;
    double decay_range_db = 0.0;   // how far the integral fell below its start
};

// `interleaved` holds `frames` frames of `channels`; channels are averaged to
// mono. False with `error` when the response is empty, silent, or the decay
// does not fall 25 dB above the noise floor (a T20 fit needs it).
bool measure_reverb(const float* interleaved, std::size_t frames, unsigned channels,
                    double sample_rate, ReverbMeasurement& out, std::string& error);

}  // namespace sonora::analyze
