// SPDX-License-Identifier: GPL-3.0-or-later
//
// Tone Match (plan ai.tone_match_neural §5, ADR-0323, ADR-0111): the
// real-time half of the guitar tone match. A fitted NAM-format network
// (feather WaveNet, or its eco variant, an LSTM 1x16 or nano) run by
// common/dsp/neural, with the post-model controls of plan §1.2 step 8:
//
//   input (summed to mono) -> gate -> input gain -> network -> cab IR
//   (optional, off by default) -> 4-band trim EQ -> output, mix
//
// Mono at heart like an amplifier; the result goes to every output channel.
// That is the model's doing, so it holds only while a model is heard. With
// no model (none installed, or both variants refused) there is no amplifier
// to sum into and each channel keeps its own signal:
//
//   each channel -> gate -> input gain -> (the latency a model would cost)
//   -> 4-band trim EQ -> output, mix
//
// so a stereo track stays stereo, and with the controls at their defaults
// the output is the input, delayed by the latency. (Until 2026-12-27 the
// no-model output was the mono sum on every channel.) A model arriving or
// leaving while the audio runs moves between the two over amp::kFadeMs.
//
// Nothing is copied from the amp: the network, its class-E timing at load,
// the resampler pair for a capture at another rate and the click-free hand
// over between two slots are the Amp processor's (amp.h), which Tone Match
// owns and drives with its own controls at unity; the IR is the Cabinet's
// (cab.h); the EQ is common/dsp's matched SVF (biquad.h).
//
// Loading (control threads only; amp.h's hand-over, released off the audio
// thread): the model is tried first, unless the "model_variant" control
// asks for the eco variant; when the class E budget (ADR-0011 §3.5) refuses
// it the eco variant is tried; when both are refused, or no model is given,
// each channel's input passes under the controls (delayed by the latency a
// 48 kHz capture would need, so PDC never moves) and status() says
// "no model installed" or why. The audio thread only reads a pointer and a
// flag.
//
// The model is a session asset (sonora/tonematch/asset_store.h): the state
// carries its sha256 and session-relative path, never the weights. The
// "model" file slot takes the asset's absolute path; its card and its eco
// variant are found beside it. Two more slots, "eco" and "card", report
// where those two were found, so a host that saves the state copies all
// three: Sonora's "Plugin Files/<sha256>/" keeps one file per folder, and a
// reopened session finds the eco variant through these slots instead of
// beside the model. They are taken in any order, and only under the names
// the model and its card give them (asset_store.h asset_files()).
#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>

#include "sonora/native/processor_base.h"

namespace sonora::ampcab {
struct NamModel;
}

namespace sonora::native {

namespace tonematch {
// Processor parameter index = contract index (sonora/tonematch/plugin_state.h)
// + 1: index 0 is the bypass every native carries.
enum : std::uint32_t {
    kBypass = 0,
    kInput,
    kGate,
    kVariant,
    kCabIr,
    kEqLow,
    kEqLowMid,
    kEqHighMid,
    kEqHigh,
    kOutput,
    kMix,
    kParamCount,
};

// The trim EQ's corners, chosen for a guitar after the amp: a low shelf
// under the body, two bells at the "mud" and "presence" regions, a high
// shelf for fizz. Fixed: the trainer matched the tone; these only trim it.
constexpr double kEqLowHz = 120.0;
constexpr double kEqLowMidHz = 450.0;
constexpr double kEqHighMidHz = 2500.0;
constexpr double kEqHighHz = 6000.0;
constexpr double kEqBellQ = 0.9;

// ADR-0011 §3.5 class E, per q128 block, for the network the amp times at
// load. The sanitizer scale is amp.h's.
struct Budget {
    double p999_us = 250.0;
    double max_us = 500.0;
};

enum class Variant { None, Model, Eco };

// For the faceplate, the report and the tests. Control threads.
struct Status {
    Variant playing = Variant::None;  // which network is (about to be) heard
    bool has_eco = false;             // the asset carries an eco variant
    double p999_us = 0.0, max_us = 0.0;
    // "no model installed", "eco variant: the model is over class E here",
    // or the refusal; never empty.
    std::string text;
};

constexpr const char* kNoModelText = "no model installed";

// File slots, by index. Append-only, like parameters.
enum : std::uint32_t { kModelSlot = 0, kEcoSlot, kCardSlot, kSlotCount };
}  // namespace tonematch

class Tonematch : public ProcessorBase {
public:
    enum class LoadResult {
        Ok,        // the model (or its eco variant, status() says) plays
        Busy,      // the previous model is not taken over yet: retry
        Refused,   // neither variant loaded; the input passes; notice() says why
    };

    // Not for the audio thread. `eco` may be null. Safe from one control
    // thread while process() runs.
    virtual LoadResult load_models(const ampcab::NamModel& model, const ampcab::NamModel* eco,
                                   std::string& message) = 0;
    // A session asset by its absolute `.nam` path (asset_store.h checks the
    // bytes against the name; the eco variant is found from the card).
    virtual LoadResult load_asset_file(const std::string& nam_path, std::string& message) = 0;
    virtual LoadResult clear_model() = 0;

    // The cabinet response the "cab_ir" switch brings in; empty = none.
    // Not for the audio thread.
    virtual bool load_cab_ir(const float* ir, std::size_t frames, double rate) = 0;

    // The last refusal, held until a model loads or is cleared (a notice the
    // operator must see, not a passing status line). Empty when none.
    virtual std::string notice() const = 0;
    virtual tonematch::Status status() const = 0;

    // Before the processor is shared with another thread; tests only.
    virtual void set_budget(tonematch::Budget budget) = 0;

protected:
    explicit Tonematch(const Descriptor& d) : ProcessorBase(d) {}
};

std::unique_ptr<Tonematch> make_tonematch();

}  // namespace sonora::native
