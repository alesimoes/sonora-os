// SPDX-License-Identifier: GPL-3.0-or-later
//
// The engine's side of a plugin editor's live graphs (ADR-0272 decisions
// 3 to 5), on the control thread: the spectrum computed from an insert's
// pre and post rings, and the gain-reduction history built from its meter
// slot 0. Nothing here runs on, or waits for, an audio thread: the rings
// are read wait-free and the FFT runs here, never in process() and never
// in the interface.
//
// The spectrum: the newest kSpectrumRingSamples samples, a Hann window, one
// real FFT, folded into api::kSpectrumBins log-spaced bins 1/3 octave wide
// (the power summed over the FFT bins inside each, so a sine reads its own
// level and pink noise reads flat), then ballistics: a rise is shown at
// once, a fall at kSpectrumFallDbPerS, as an analyser's display does.
#pragma once

#include <array>
#include <complex>
#include <cstdint>
#include <map>
#include <memory>
#include <set>
#include <vector>

#include "sonora/api/messages.h"
#include "sonora/api/plugin_graphs.h"
#include "sonora/dsp/fft.h"
#include "sonora/plugin/telemetry.h"

namespace sonora {

inline constexpr float kSpectrumFloorDb = -120.0f;
inline constexpr float kSpectrumFallDbPerS = 30.0f;

// One ring's analyser. Allocates in its constructor only.
class SpectrumAnalyzer {
public:
    SpectrumAnalyzer();
    // Takes what the ring holds since the last call. When at least one full
    // window has arrived, recomputes the bins, applies `elapsed_s` of fall,
    // writes api::kSpectrumBins dB values to `bins` and returns true.
    bool update(const plugin::SpectrumRing& ring, double sample_rate, double elapsed_s, float* bins);
    // Samples the writer overwrote before they were read, since creation.
    uint32_t lost() const { return lost_; }
    // The bins of one window, without ballistics (tests, and update()).
    void analyse(const float* window, double sample_rate, float* bins);

private:
    dsp::RealFft fft_;
    std::vector<double> hann_;
    std::vector<double> frame_;
    std::vector<std::complex<double>> spectrum_;
    std::vector<float> history_;  // the newest kSpectrumRingSamples, oldest first
    std::vector<float> chunk_;
    std::vector<float> shown_;
    uint32_t cursor_ = 0;
    bool cursor_set_ = false;
    uint32_t filled_ = 0;
    uint32_t lost_ = 0;
    double window_power_ = 1.0;
};

// The last api::kGrHistoryPoints values of an insert's gain reduction.
class GrHistory {
public:
    void push(float db);
    // Oldest first.
    void copy(std::vector<float>& out) const;
    std::size_t size() const { return count_; }

private:
    std::array<float, api::kGrHistoryPoints> values_{};
    std::size_t next_ = 0;
    std::size_t count_ = 0;
};

// Per insert: which ones a client watches, their analysers and histories.
class PluginGraphs {
public:
    // plugin.graph.watch / unwatch. An unwatched insert's spectrum state is
    // dropped and its plugin told to stop filling the rings.
    void watch(uint64_t insert, bool on);
    bool watched(uint64_t insert) const { return watched_.count(insert) != 0; }
    // A new session: nobody watches anything of the last one.
    void clear();

    // A value that changes whenever there is something new to send for the
    // insert: the snapshot's sequence, mixed for a watched insert with how
    // far its post ring has been written (an EQ publishes no meter, so its
    // sequence alone would never change while only its spectrum moves).
    static uint32_t progress(uint32_t sequence, const plugin::TelemetryBlock* block, bool watched);

    // For a frame about to be sent: tells the plugin whether to fill its
    // rings (`block` is the engine's writable view of the insert's block,
    // null when there is none), appends the gain-reduction sample when the
    // frame carries meter slot 0, and fills `frame`'s spectrum (watched
    // inserts only) and history sections.
    // `gr_slot0`: the catalog says meter 0 is a gain reduction (ADR-0272
    // decision 3; a processor of ADR-0057's time may use it for a level).
    void fill(uint64_t insert, plugin::TelemetryBlock* block, bool gr_slot0, double sample_rate,
              uint64_t now_ns, api::PluginTelemetry& frame);

    // Drops the state of every insert not in `live` (it left the chain).
    void forget_except(const std::set<uint64_t>& live);

private:
    struct Spectra {
        SpectrumAnalyzer pre, post;
        std::vector<float> pre_bins, post_bins;
        uint64_t last_ns = 0;
    };
    std::set<uint64_t> watched_;
    std::map<uint64_t, std::unique_ptr<Spectra>> spectra_;
    std::map<uint64_t, GrHistory> history_;
};

}  // namespace sonora
