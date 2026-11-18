// SPDX-License-Identifier: GPL-3.0-or-later
//
// The analytic response of a native processor (ADR-0272 decision 1): what
// its editor's graph draws, computed from a COPY of the parameter values,
// never from live DSP state.
//
// Why a separate, const model rather than a curve process() publishes:
// - any thread may evaluate it while process() runs, because it reads only
//   the ParamSnapshot it is handed (the host's control thread keeps its own
//   copy of the values it forwards; it never reads the processor's);
// - process() pays nothing for a graph nobody looks at;
// - the measurement harness checks the same function against a measured
//   sweep (slice B: within 0.5 dB), so the graph cannot drift from the
//   sound.
//
// No method allocates: the caller owns every array. Every method is
// noexcept and bounded, so it stays safe even if a host calls it on a hot
// path. A model is static data for the processor's lifetime.
#pragma once

#include <cmath>
#include <cstdint>

namespace sonora::native {

// What the graph shows. Append-only; harmonics(), shape() and decay() are the
// last three's methods (slice D).
enum class ResponseKind : std::uint8_t {
    None = 0,
    Frequency = 1,  // magnitude in dB over log frequency (EQ, filters)
    Transfer = 2,   // static output level over input level, both dB (dynamics)
    Harmonics = 3,  // harmonics 2..8 of a sine (saturation)
    Shape = 4,      // one LFO period (modulation)
    Decay = 5,      // energy over time (delay, reverb)
};

// The fixed axes of the slice D graphs, so a curve needs no descriptor to be
// drawn (and the editor and the harness agree on them).
inline constexpr float kHarmonicsRefDb = -12.0f;   // the sine harmonics() assumes, peak dBFS
inline constexpr float kHarmonicsFloorDb = -90.0f;
inline constexpr std::uint32_t kHarmonicsCount = 7;  // harmonics 2 .. 8
inline constexpr float kDecaySeconds = 4.0f;
inline constexpr float kDecayFloorDb = -60.0f;

// A copy of a processor's parameter values in plain units, by table index.
// A view: the caller owns `values` and keeps it alive for the call.
struct ParamSnapshot {
    const float* values = nullptr;
    std::uint32_t count = 0;
    // The host transport's tempo in BPM when it gave one, else 0: the models
    // of a tempo-synced processor (the delay) use it as the processor does,
    // before their own tempo parameter. Not a parameter, so it is not in
    // `values`.
    double host_tempo_bpm = 0.0;
    // A value out of range or not finite reads `fallback`, so a model never
    // computes on garbage from a short or scribbled copy.
    float get(std::uint32_t index, float fallback) const noexcept {
        if (values == nullptr || index >= count) return fallback;
        const float v = values[index];
        return std::isfinite(v) ? v : fallback;
    }
};

// What a node stands for; the numbers are plugin::TelemetryNodeKind's and
// api::PluginNodeKind's (ADR-0272). Append-only.
enum class NodeKind : std::uint32_t { Band = 0, Threshold = 1, Knee = 2, Ceiling = 3 };

// A drag handle on the graph. Indices are parameter-table indices, -1 for
// none; an editor turns a gesture into ordinary, undoable parameter edits
// of these (ADR-0011 §4.4: the graph is a view on the parameters).
struct GraphNode {
    NodeKind kind = NodeKind::Band;
    std::int32_t band = -1;          // the band index frequency() takes
    std::int32_t x_param = -1;       // horizontal drag: frequency, threshold
    std::int32_t y_param = -1;       // vertical drag: gain
    std::int32_t wheel_param = -1;   // the wheel: Q, ratio
    std::int32_t bypass_param = -1;  // a double-click toggles it
    float x = 0.0f;                  // where it sits, in the graph's x unit
    float y = 0.0f;                  // and y unit
    bool active = true;              // false: drawn hollow (band bypassed)
};

class ResponseModel {
public:
    virtual ~ResponseModel() = default;

    virtual ResponseKind kind() const noexcept = 0;
    // True when process() feeds the spectrum tap (Telemetry::spectrum_pre
    // and spectrum_post); only the EQs do (ADR-0272 §5).
    virtual bool spectrum() const noexcept { return false; }
    // True when the curves depend on ParamSnapshot::host_tempo_bpm, so the
    // publisher redraws when the host's tempo moves (and only then: a heavy
    // model is not recomputed for a tempo it ignores).
    virtual bool follows_host_tempo() const noexcept { return false; }
    // How many bands frequency() can show one of; 0 for a single curve.
    virtual std::uint32_t bands(const ParamSnapshot& p) const noexcept {
        (void)p;
        return 0;
    }

    // Frequency: the magnitude in dB at each of `n` frequencies `hz`, at
    // `sample_rate`; `band` -1 for the whole response, else that band
    // alone. The default is flat.
    virtual void frequency(const ParamSnapshot& p, double sample_rate, const float* hz, float* db,
                           std::uint32_t n, int band) const noexcept {
        (void)p;
        (void)sample_rate;
        (void)hz;
        (void)band;
        for (std::uint32_t i = 0; i < n; ++i) db[i] = 0.0f;
    }
    // Transfer: the static output level in dB for each input level in dB,
    // after the detector has settled. The default is unity.
    virtual void transfer(const ParamSnapshot& p, const float* in_db, float* out_db,
                          std::uint32_t n) const noexcept {
        (void)p;
        for (std::uint32_t i = 0; i < n; ++i) out_db[i] = in_db[i];
    }
    // Harmonics: the level in dB of harmonics 2 .. n + 1 of a sine at the
    // reference level (kHarmonicsRefDb), relative to the fundamental, at the
    // output; a floor of kHarmonicsFloorDb. Alongside it, transfer() draws
    // the static curve. The default is silence.
    virtual void harmonics(const ParamSnapshot& p, float* db, std::uint32_t n) const noexcept {
        (void)p;
        for (std::uint32_t i = 0; i < n; ++i) db[i] = -120.0f;
    }
    // Shape: `n` points of one period of the modulation, -1 .. +1, scaled by
    // the depth (so a depth of 0 is a flat line), `channel` 0 or 1 (stereo
    // spread moves the right one). The default is flat.
    virtual void shape(const ParamSnapshot& p, int channel, float* y, std::uint32_t n) const noexcept {
        (void)p;
        (void)channel;
        for (std::uint32_t i = 0; i < n; ++i) y[i] = 0.0f;
    }
    // Decay: the level in dB (relative to the input) of what comes out
    // `n` points evenly over 0 .. kDecaySeconds after an impulse, of
    // `channel` 0 or 1, floored at kDecayFloorDb. The default is the floor.
    virtual void decay(const ParamSnapshot& p, int channel, float* db, std::uint32_t n) const noexcept {
        (void)p;
        (void)channel;
        for (std::uint32_t i = 0; i < n; ++i) db[i] = -120.0f;
    }
    // The drag handles, at most `max` (the host asks for at most
    // plugin::kMaxTelemetryNodes), written to `out`; returns how many.
    virtual std::uint32_t nodes(const ParamSnapshot& p, GraphNode* out, std::uint32_t max) const noexcept {
        (void)p;
        (void)out;
        (void)max;
        return 0;
    }
};

}  // namespace sonora::native
