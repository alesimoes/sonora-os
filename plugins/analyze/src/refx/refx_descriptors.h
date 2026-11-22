// SPDX-License-Identifier: GPL-3.0-or-later
//
// The classical descriptors of the reference FX analysis (ADR-0339, plan
// ai.reference_fx_analysis §5.2): width, reverb, modulation. Each measures
// one separated stem with plain DSP and answers with method Dsp and grade
// Approximate or NotReached, never Matched or Exact: only the search
// (analysis by synthesis) can grade Matched, and a blind estimate from a mix
// is never Exact. Time-based ones (reverb, modulation) refuse a stem whose
// leakage is worse than -6 dB. Offline, allocate; never in a `process`.
#pragma once

#include <string>

#include "sonora/analyze/refx_pipeline.h"

namespace sonora::analyze {

// Stereo width. Mean and 5th-percentile inter-channel correlation (0.5 s
// blocks), side/mid energy per region (all, <250 Hz, 250 Hz-4 kHz, >4 kHz),
// and the L/R lag of the strongest cross-correlation peak within +-30 ms
// (the Haas region; positive = right delayed). Params: correlation,
// correlation_p5, side_mid_db, side_mid_db_low, side_mid_db_mid,
// side_mid_db_high, haas_lag_ms, haas_peak.
class RefxWidthDescriptor final : public RefxDescriptor {
public:
    RefxKind kind() const override { return RefxKind::Width; }
    bool describe(const RefxStemAudio& stem, double tempo_bpm, RefxEffect& out, std::string& error) override;
};

// Reverb decay time per octave band. Blind estimate from free decays in the
// stem (notes and hits that end before the next one): the energy envelope of
// each band is followed from a local peak down to -25 dB, a line is fitted
// between -5 and -25 dB (the T20 range of ISO 3382-1) and extrapolated to
// -60 dB; the median over all decays found is the band's value. Params:
// decay_s_250, decay_s_500, decay_s_1k, decay_s_2k, decay_s_4k (only the
// bands with at least 3 decays), decays_1k (how many decays backed the 1 kHz
// value). Not reached when the 1 kHz band has fewer than 3 clean decays:
// dense, sustained material has no gaps to read a tail from.
class RefxReverbDescriptor final : public RefxDescriptor {
public:
    RefxKind kind() const override { return RefxKind::Reverb; }
    bool describe(const RefxStemAudio& stem, double tempo_bpm, RefxEffect& out, std::string& error) override;
};

// Chorus, flanger-like or doubling: a delayed copy of the stem at 4-35 ms
// whose delay may sweep. Per 85 ms block the autocorrelation of the
// spectrally whitened signal (the spectrum divided by its local mean, which
// keeps the comb a delayed copy leaves and removes the stem's own colour)
// gives the copy's lag and strength; the lag over time gives the sweep's
// depth and rate. Params: delay_ms, depth_ms, rate_hz (0 when the lag does
// not sweep periodically), comb_strength, periodicity (0..1), valid_blocks
// (fraction with a copy found). Tonal, sustained material makes false combs
// (its own pitch period), so the reason says "blind" and the grade stays
// Approximate at best.
class RefxModulationDescriptor final : public RefxDescriptor {
public:
    RefxKind kind() const override { return RefxKind::Modulation; }
    bool describe(const RefxStemAudio& stem, double tempo_bpm, RefxEffect& out, std::string& error) override;
};

}  // namespace sonora::analyze
