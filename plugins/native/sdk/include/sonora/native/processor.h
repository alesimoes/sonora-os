// SPDX-License-Identifier: GPL-3.0-or-later
//
// sonora::native::Processor, the one interface every native processor
// implements (ADR-0011 §1.2). The format adapters (LV2, VST3; N1) translate
// it; the measurement harness renders through it; a promotion into the
// engine (§1.4) would call it directly. No processor sees a plugin format.
#pragma once

#include <cstdint>

#include "sonora/native/files.h"
#include "sonora/native/param.h"
#include "sonora/native/response.h"
#include "sonora/native/state_data.h"
#include "sonora/native/ui_hints.h"
#include "sonora/rt.h"

namespace sonora::native {

struct Descriptor {
    const char* id;        // reverse-domain, stable: "org.sonora.eq"
    const char* name;      // ours (ADR-0011 §5)
    const char* category;  // "EQ", "Dynamics", "Delay", "Modulation"
    std::uint32_t state_version;
    const ParamInfo* params;
    std::uint32_t param_count;
    std::uint32_t min_channels, max_channels;
    bool sidechain;  // accepts a key input
};

// A parameter change at a sample offset inside the block. Events are
// sorted by offset; the VST3 adapter passes VST3's offsets through, the LV2
// adapter delivers at offset 0 (ADR-0011 §2.4, "Automation").
struct ParamEvent {
    std::uint32_t offset;
    std::uint32_t index;
    float value;  // plain units, not normalised
};

struct Transport {
    double tempo_bpm = 120.0;
    bool tempo_valid = false;  // false: processors use their own tempo parameter
    // True while the host renders to a file rather than to a listener. A
    // processor with an audition (A/B, delta, a mono check) plays its normal
    // path then, so a check left on is never printed (ADR-0389 section 6).
    bool offline = false;
};

struct AudioBuffers {
    const float* const* in;
    float* const* out;  // may alias `in`
    const float* const* sidechain;  // null when the host has none
    std::uint32_t channels;
    std::uint32_t sidechain_channels;
    std::uint32_t frames;
};

class Processor {
public:
    virtual ~Processor() = default;

    virtual const Descriptor& descriptor() const noexcept = 0;

    // Not real-time: allocates every buffer, FFT plan and table. Applies
    // `reconfigures` parameters. Returns false for an unsupported layout.
    virtual bool prepare(double sample_rate, std::uint32_t max_frames,
                         std::uint32_t channels) = 0;
    // Clears all signal state (filters, delay lines, detectors), keeping
    // parameters. Real-time safe.
    virtual void reset() noexcept = 0;
    // Exact latency in samples for the prepared configuration. Changes only
    // through prepare().
    virtual std::uint32_t latency() const noexcept = 0;

    virtual void process(const AudioBuffers& io, const ParamEvent* events,
                         std::uint32_t event_count, const Transport& transport) noexcept SONORA_RT = 0;

    virtual float param(std::uint32_t index) const noexcept = 0;
    // Sets a value at once, without smoothing: for state restore, offline
    // setup, and the values a format adapter hands over before the first
    // block (format/bridge.h). Real-time safe (bounded arithmetic, no
    // allocation), but a playing host sends events instead, or the change
    // is a step. A reconfiguring value waits for the next prepare().
    virtual bool set_param(std::uint32_t index, float value) noexcept SONORA_RT = 0;

    // The processor's file slots, or null when it has none (most do not).
    // For control threads: see files.h.
    // What an editor draws beyond the table (ui_hints.h), or null: static
    // data, valid for the processor's lifetime.
    virtual const UiHints* ui_hints() const noexcept { return nullptr; }

    // The analytic model of what this processor does to a signal, for its
    // editor's graph (response.h, ADR-0272), or null: no graph. Static for
    // the processor's lifetime and a pure function of a parameter copy, so
    // a control thread evaluates it while process() runs.
    virtual const ResponseModel* response() const noexcept { return nullptr; }

    virtual FileSlots* files() noexcept { return nullptr; }
    virtual const FileSlots* files() const noexcept { return nullptr; }

    // What the processor learned from the signal and keeps in its state, or
    // null (nearly every processor): see state_data.h. Control threads.
    virtual StateData* state_data() noexcept { return nullptr; }
    virtual const StateData* state_data() const noexcept { return nullptr; }
};

}  // namespace sonora::native
