// SPDX-License-Identifier: GPL-3.0-or-later
//
// Sonora Tube Drive (neural) (ADR-0322, ADR-0011 §3.3): the network we
// trained on our own triode stage (plugins/native/tube at drive +12 dB), as
// a processor of its own. The capture is compiled into the library
// (captures/sonora-tube-drive.nam, the manifest's bytes), so the plugin
// needs no file, no path and no model folder: adding the insert is enough.
//
//   input (summed to mono) -> input gain -> network -> output, mix
//
// Mono at heart, as the capture is: a stereo input is summed to one signal,
// the network runs once and its output goes to every channel. It is one
// fixed sound: the network learned one drive setting, so "Input" (the level
// that reaches it) is the only drive control there is. Above 0 dBFS at the
// network's input the signal is outside what it was trained on.
//
// The network, its class-E timing at load (ADR-0011 §3.5), the resampler
// pair for a session not at 48 kHz and the latency that pair costs are the
// Amp processor's (amp.h), which this one owns and runs at unity. When the
// timing refuses the capture on this machine the input passes through,
// delayed by the latency, and status() says why; the next prepare() tries
// again. The "model" meter (ui_hints) is 1 while the network is heard.
//
// Latency: 0 at 48 kHz, the resampler pair's group delay at any other rate,
// exactly (amp.h); it changes only through prepare(). The dry path of the
// mix and the bypass are delayed by it.
#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <string_view>

#include "sonora/native/processor_base.h"

namespace sonora::native {

namespace tubeneural {
enum : std::uint32_t {
    kBypass = 0,
    kInput,
    kOutput,
    kMix,
    kParamCount,
};

// Meter slots (ui_hints): input and output peak, and whether the network
// is the one heard (1) or the input passes (0).
enum : std::uint32_t { kMeterIn = 0, kMeterOut, kMeterModel, kMeterCount };

// ADR-0011 §3.5 class E, per q128 block.
struct Budget {
    double p999_us = 250.0;
    double max_us = 500.0;
};

// For the tests and a faceplate. Control threads.
struct Status {
    bool loaded = false;  // the network is (about to be) heard
    double p999_us = 0.0, max_us = 0.0;  // its load-time timing on this machine
    // "model", or why the input passes instead; never empty.
    std::string text;
};

// The capture's bytes as compiled in: the `.nam` text of the manifest entry
// `sonora-tube-drive` (plugins/native/ampcab/captures).
std::string_view capture_bytes() noexcept;
}  // namespace tubeneural

class TubeNeural : public ProcessorBase {
public:
    virtual tubeneural::Status status() const = 0;
    // Before the processor is shared with another thread; tests only (a
    // loaded test machine must not decide whether the network loads).
    virtual void set_budget(tubeneural::Budget budget) = 0;

protected:
    explicit TubeNeural(const Descriptor& d) : ProcessorBase(d) {}
};

std::unique_ptr<TubeNeural> make_tubeneural();

}  // namespace sonora::native
