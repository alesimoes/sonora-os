// SPDX-License-Identifier: GPL-3.0-or-later
//
// Tone Match Drum (plan ai.tone_match_drums_neural §5 slice D2, ADR-0325,
// ADR-0326, ADR-0327): the real-time half of the kick / snare tone match.
//
//   input (summed to mono) -> input gain -> [Aligned look-ahead]
//     -> Shape (gate, transient, compressor, 4 bells, saturator; amount)
//     -> Timbre (a fitted feather WaveNet `.nam`, or its eco LSTM)
//     -> [+ Voice: RESERVED, inert, kVoiceAvailable = false]
//     -> 4-band trim EQ -> output, mix against the latency-aligned input
//
// Mono at heart, as a drum mic is; the result goes to every output channel.
//
// Shape is our own fixed DSP, not a copy: the Gate, Transient, Compressor
// and Saturator natives, owned and driven with the Shape parameters as
// sample-accurate events (so their own smoothers ramp them), and four
// matched-design bells (biquad.h, M. Vicanek's matched second-order
// filters) between the compressor and the saturator. The fit
// (training/drumtone, D1a) tunes these parameters through a differentiable
// twin; this C++ path is the truth Verify renders through.
//
// Timbre is the Amp processor (amp.h), owned at unity: the network from
// common/dsp/neural, its class-E timing at load, the resampler pair for a
// model at another rate, and its hand-over (two slots, release store,
// acquire at a block boundary, faded; the replaced network freed on the
// next load, off the audio thread). Loading (control threads only): the
// feather model first unless "timbre_variant" says eco; refused by class E
// (ADR-0011 §3.5), the eco variant is tried; both refused, or no model,
// the stage passes the input through and status() says "no model
// installed" or why, as a held notice.
//
// Latency: the Timbre stage's (0 at 48 kHz, the trainer's rate; a
// resampler pair otherwise, as the amp) plus the Aligned look-ahead
// (latency_samples() of the contract, 1.5 ms, off by default). The base
// class's bypass is compensated by it.
//
// Voice (ADR-0327 §3) is reserved: its parameters exist so the state is
// final, they do nothing, and stage_report() says why.
#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "sonora/native/processor_base.h"
#include "sonora/tonematch_drum/plugin_state.h"

namespace sonora::ampcab {
struct NamModel;
}

namespace sonora::native {

namespace tonematch_drum {

// Processor parameter index = contract index (sonora/tonematch_drum/
// plugin_state.h, Param) + 1: index 0 is the bypass every native carries.
constexpr std::uint32_t index_of(::sonora::tonematch_drum::Param p) noexcept {
    return static_cast<std::uint32_t>(p) + 1;
}
constexpr std::uint32_t kParamCount = static_cast<std::uint32_t>(::sonora::tonematch_drum::kParamCount) + 1;

// The trim EQ's corners, for a drum after the network: a low shelf under
// the sub, bells at the "box" and the "crack / beater" regions, a high
// shelf for the air and wires. Fixed: the fit matched the tone; these trim.
constexpr double kTrimLowHz = 80.0;
constexpr double kTrimLowMidHz = 400.0;
constexpr double kTrimHighMidHz = 3000.0;
constexpr double kTrimHighHz = 8000.0;
constexpr double kTrimBellQ = 0.9;
// Shape's bells: one Q for all four, broad enough that the fit moves
// regions, not resonances (ADR-0326 §2 keeps narrow notches out of Shape).
constexpr double kShapeBellQ = 1.0;

// ADR-0011 §3.5 class E per q128 block (p99.9 and max), for the network
// the amp times at load. Scaled under sanitizers as amp.h does.
struct Budget {
    double p999_us = 250.0;
    double max_us = 500.0;
};

enum class Variant { None, Feather, Eco };

// For the faceplate, the report and the tests. Control threads.
struct Status {
    Variant playing = Variant::None;
    bool has_eco = false;
    double p999_us = 0.0, max_us = 0.0;
    // "no model installed", "eco variant: ...", "Timbre off", or the
    // refusal; never empty.
    std::string text;
};

constexpr const char* kNoModelText = "no model installed";
constexpr const char* kTimbreOffText = "Timbre off";

// A feather Timbre file is a few hundred KiB; this cap refuses a hostile
// or wrong file from its size, before reading it.
constexpr std::size_t kMaxTimbreBytes = 8u << 20;

}  // namespace tonematch_drum

class TonematchDrum : public ProcessorBase {
public:
    enum class LoadResult {
        Ok,       // a variant plays (status() says which)
        Busy,     // the previous model is not taken over yet: retry
        Refused,  // nothing loaded; the input passes cleanly; notice() says why
    };

    // Not for the audio thread. `eco` may be null. Safe from one control
    // thread while process() runs.
    virtual LoadResult load_models(const ampcab::NamModel& feather, const ampcab::NamModel* eco,
                                   std::string& message) = 0;
    // The Timbre asset of a saved state, from `<session_dir>/<relative_path>`:
    // the bytes are checked against the sha256 and the architecture against
    // the state's before anything is built. Missing or corrupt: Refused, the
    // input passes, the notice names the file.
    virtual LoadResult load_timbre(const ::sonora::tonematch_drum::PluginState& state,
                                   const std::string& session_dir, std::string& message) = 0;
    virtual LoadResult clear_model() = 0;

    // The whole saved state (plugin_state.h): parameters, class, Timbre
    // asset. Parameters are applied even when the asset is refused (the
    // owner's Shape still plays). Control thread, while process() is not
    // running (a host restores state before activation; the parameters go
    // through set_param, which the base does not guard across threads).
    virtual LoadResult apply_state(const ::sonora::tonematch_drum::PluginState& state,
                                   const std::string& session_dir, std::string& message) = 0;
    virtual ::sonora::tonematch_drum::PluginState capture_state() const = 0;

    // The editor's Shape / Timbre / Voice strip: the contract's report with
    // Timbre marked inactive when no network plays (and why).
    virtual std::vector<::sonora::tonematch_drum::StageStatus> stages() const = 0;

    virtual std::string notice() const = 0;
    virtual tonematch_drum::Status status() const = 0;

    // Before the processor is shared with another thread; tests only.
    virtual void set_budget(tonematch_drum::Budget budget) = 0;

protected:
    explicit TonematchDrum(const Descriptor& d) : ProcessorBase(d) {}
};

std::unique_ptr<TonematchDrum> make_tonematch_drum();

}  // namespace sonora::native
