// SPDX-License-Identifier: GPL-3.0-or-later
//
// Note onsets of a distorted guitar (ADR-0381 §1.2), non-causal: the onset
// function is log spectral flux plus weighted phase deviation (Dixon, "Onset
// detection revisited", DAFx 2006) on a pre-emphasised signal, 5 ms hop;
// peaks are picked against a centred moving mean with look-ahead and
// look-back, then moved back to where the energy starts to rise.
// Offline; allocates.
#pragma once

#include <atomic>
#include <cstdint>
#include <vector>

#include "gl_audio.h"

namespace sonora::analyze::guitar_layer {

struct Onset {
    std::int64_t at = 0;       // frame of the input
    double strength = 0.0;     // 0..1, the peak against the loudest peaks
};

// The short-time level the analysis reads: RMS in dB per hop (5 ms), each
// over 10 ms centred on hop * i.
struct Envelope {
    std::size_t hop = 240;
    std::vector<double> db;
    double at(std::int64_t frame) const;   // the hop containing `frame`
};

Envelope make_envelope(const Mono& m);

// False only when cancelled. Onsets in time order, at least 50 ms apart.
bool detect_onsets(const Mono& m, const Envelope& env, std::vector<Onset>& out, const std::atomic<bool>* cancel);

}  // namespace sonora::analyze::guitar_layer
