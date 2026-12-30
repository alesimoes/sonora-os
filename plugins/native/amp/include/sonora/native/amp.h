// SPDX-License-Identifier: GPL-3.0-or-later
//
// Amp (ADR-0011 stage N3 §4.3, ADR-0111 §5-6): a NAM-format capture of an
// amplifier, a WaveNet or an LSTM from common/dsp/neural, run on the input.
// Mono at heart, as an amplifier is: a stereo input is summed to one
// signal, the capture runs once, and its output goes to every channel.
//
// The capture is data, not a parameter. A control thread loads it, never
// the audio thread (amp_loader.cpp):
// - The kernel is built and prepared, and when the session is not at the
//   capture's rate the resampler pair is designed (amp_resampler.h). Then a
//   q128 block is timed (§3.5's p99.9 and max, ADR-0111 §5): a capture over
//   the class-E budget is refused with a held notice naming the figure and
//   the budget, and never reaches the audio thread. It is never run at a
//   lower quality instead.
// - A capture that fits is handed over as the cabinet hands over a
//   response: two slots, a release store, an acquire load at a block
//   boundary, the wet path faded out over kFadeMs, swapped, held at zero
//   while the new network settles, and faded in. Nothing is allocated or
//   freed in process(). A load while the last is still being taken over
//   is Busy.
//
// Latency (changes only through prepare(), processor.h): the resampler
// pair's group delay when the capture's rate is not the session's, else 0,
// exactly. With no capture the amp reports what a 48 kHz capture (the
// format's default rate) would need, so loading the usual capture into a
// running session never moves PDC; with nothing loaded it passes the input
// through, delayed by that latency. A capture whose rate needs another
// latency is kept and Deferred: it plays from the next prepare().
//
// Level: "normalise" (on by default) trims the capture's output from its
// metadata.loudness to kReferenceDb; a capture without one stays at unity,
// and status() says which (the faceplate shows it).
//
// The capture is the amp's one file slot, "model" (`.nam`, files.h): the
// plugin state carries its path. Loading an empty path clears it.
//
// The plugin's amp, make_amp_plugin(), is never empty: with no file in the
// slot it plays the capture compiled into the library (the manifest's
// `sonora-tube-drive`, a network we trained on our own triode stage,
// ADR-0321 and ADR-0322; default_capture_bytes()), so the insert is an amp
// the moment it is added. A state that names a file plays that file, as
// before; an empty path, and clear_capture(), go back to the built-in one.
// status().builtin says which is heard. The built-in capture is held to
// class E like any other: refused on this machine, the input passes, the
// notice says why and the next prepare() tries again. make_amp() is the amp
// with nothing built in, for a processor that owns one and loads its own
// network (Tone Match, AS Neural Tube).
//
// The plugin's amp has a second way to make its sound (ADR-0392, state
// version 2): "voice". Capture, its default and what a state without the key
// holds, is everything above, sample for sample. The other choices are
// amplifiers computed from their circuits (src/voice_engine.h): a gain
// stage or more, a real tone stack, a push-pull output stage on a sagging
// supply. They use the controls from "gain" on, which the capture ignores,
// and "normalise" does nothing there: a voice sets its own level. A voice
// is not summed to mono, and has its own latency, so "voice" is a
// reconfiguring parameter. While a voice plays, a capture loaded into the
// slot is checked and kept, and plays when "voice" goes back to Capture.
// make_amp() has the first five parameters only.
//
// State version 3 (ADR-0417) appends the heads to "voice" (src/heads):
// cascades of gain stages, one voicing a head (amendment 3). The controls
// only they have start at "channel". Their switches change the cascade, so
// they reconfigure as "voice" does. "quality": Eco oversamples every head 4x
// (2x from 88.2 kHz), Standard, the default, as much as the head needs to hold
// -70 dBc; a head's latency depends on the rate alone, so neither quality nor a
// channel change moves PDC.
//
// A head is a rig: it plays through a cabinet of its own (the parameters from
// "cab" on; src/heads/head_rig.h), by default the one it is usually met with.
// Speaker and box also load its power stage. "cab" off takes the microphone's
// side out, for AS Cab or a response after the amp; the load stays.
// "cab_mic_on" off keeps the speakers and box and takes the microphone's colour
// out. The other
// voices and the capture have no cabinet and ignore all seven.
//
// "cab_box" puts another response where the cabinet plays: with a head ("cab"
// on) or with "head_on" off. Own is AS Cab's: the "ir" file slot (a .wav) or
// the built-in response, with "cab_trim" and "cab_normalise"; the older six
// are its computed cabinets, with "cab_mic" and "cab_position". Shape and
// speaker still load a head's power stage. "cab_low_cut" and "cab_high_cut"
// filter whichever cabinet plays and are out of circuit at their end stops.
// Their defaults are the shape and no cuts, as every older state.
//
// "head_on" off takes the amplifier out, whatever the voice: gate, preamp,
// tone stack, output stage or capture. The input, after "input", goes through
// the cabinet and its microphone alone, for a guitar recorded with its
// distortion; with "cab" off too it passes as it is. Then the six above count
// for every voice. The latency does not change, and the switch can be thrown
// while the audio runs. On by default, also for a state without the key, so
// the state version stays 3 (src/head_off.cpp).
#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "sonora/native/amp_model.h"
#include "sonora/native/amp_timing_clock.h"
#include "sonora/native/processor_base.h"

namespace sonora::native {

namespace amp {
enum : std::uint32_t {
    kBypass = 0,
    kInput,
    kOutput,
    kMix,
    kNormalise,
    kBaseParamCount,  // make_amp() ends here
    // State version 2, make_amp_plugin() only.
    kVoice = kBaseParamCount,
    kGain,
    kBass,
    kMiddle,
    kTreble,
    kPresence,
    kDepth,
    kMaster,
    kSag,
    kBright,
    kTight,
    kGate,
    // State version 3 (ADR-0417): the heads. No other voice reads them. The
    // knobs of a head's second and third channel follow the first's in order.
    kChannel,
    kGain2,
    kBass2,
    kMiddle2,
    kTreble2,
    kPresence2,
    kMaster2,
    kGain3,
    kBass3,
    kMiddle3,
    kTreble3,
    kPresence3,
    kMaster3,
    kCut,
    kCrunch,
    kCascade,
    kBoost,
    kNotch,
    kMode,
    kRectifier,
    kTubes,
    kPower,
    kQuality,
    // The heads' cabinet. 0 of shape, speaker and mic is Matched
    // (cabinets::rig()); position and distance are AS Cab's.
    kCab,
    kCabShape,
    kCabSpeaker,
    kCabMic,
    kCabPosition,
    kCabDistance,
    // Off: the amplifier is out and the cabinet plays the input. Every voice.
    kHeadOn,
    // Off: the cabinet is heard with no microphone's colour (cab_model.h).
    // With "cab" off there is neither, whatever this says.
    kCabMicOn,
    // AS Cab's part that the heads' cabinet lacked (ADR-0392), appended.
    // "cab_box": which response plays where the cabinet does (kBoxShape: the
    // shape above; kBoxOwn: the loaded or built-in one; then the older six,
    // in AS Cab's order).
    kCabBox,
    kCabLowCut,
    kCabHighCut,
    kCabTrim,
    kCabNormalise,
    kParamCount,
};
// The choices of kVoice, in order. From Razor on they are heads: amplifiers
// with a panel, switches and channels of their own. CrownHead is not Crown:
// the older voice stays as it is, for the mixes that hold it.
enum class Voice : std::uint32_t {
    Capture = 0, Glass, Tweed, Crown, Molten,
    Razor, Brass, CrownHead, Anvil, Chime, Bulwark, Forge, Ember, Apex,
};
// The choices of kCabBox; above kBoxOwn, AS Cab's "cabinet" plus kBoxOwn.
constexpr std::uint32_t kBoxShape = 0, kBoxOwn = 1;
constexpr double kFadeMs = 4.0;
// The level a capture with metadata.loudness is trimmed to: about where a
// DI'd guitar through a clean channel sits, so switching captures keeps
// the level and the input gain is what drives them.
constexpr double kReferenceDb = -18.0;
// A loudness further than this from the reference is not believed: the
// trim stops there.
constexpr double kMaxTrimDb = 24.0;

// A build instrumented by a sanitizer runs the kernel several times slower,
// so it is given twice the class bars (owner, 2026-11-12). The shipped build
// is never instrumented, so the product's bars do not move. The real-time
// sanitizer is one of them (2026-11-29): under it the eco network of the drum
// plug-in took 254 us against 250 and the tube network's bundle renders were
// refused, with no real-time report in either.
#if defined(__SANITIZE_ADDRESS__) || defined(__SANITIZE_THREAD__)
#define SONORA_AMP_INSTRUMENTED 1
#elif defined(__has_feature)
#if __has_feature(address_sanitizer) || __has_feature(thread_sanitizer) || __has_feature(realtime_sanitizer)
#define SONORA_AMP_INSTRUMENTED 1
#endif
#endif
#ifdef SONORA_AMP_INSTRUMENTED
constexpr double kBudgetScale = 2.0;
#else
constexpr double kBudgetScale = 1.0;
#endif

// ADR-0011 §3.5 class E, per q128 block: p99.9 and max.
struct Budget {
    double p999_us = 250.0 * kBudgetScale;
    double max_us = 500.0 * kBudgetScale;
};
// The load-time timing: blocks per run, runs (the per-block minimum).
constexpr int kTimedBlocks = 400;
constexpr int kTimedRuns = 2;
constexpr std::uint32_t kTimedBlock = 128;

// What a load hands the amp: a way to build the network (called once per
// prepare, so it is rebuilt for each session rate), and the capture's rate
// and loudness.
struct CaptureSource {
    std::function<std::unique_ptr<NeuralModel>(std::string* error)> make;
    double rate = 48000.0;
    bool has_loudness = false;
    double loudness_db = 0.0;
    // Take off what the network gives for silence. A drive's network idles at
    // a small constant (the tube-drive capture at -0.001176, -58.6 dBFS): on
    // a silent track that is DC from the first sample, a click when the
    // insert is added and an offset in everything after it. The constant is
    // measured when the capture is built (chain.h, remove_idle) and
    // subtracted, so silence in is silence out and nothing below it is
    // filtered. Off for a capture from a file: its sound is the file's.
    bool remove_idle = false;
    // The capture compiled into the plugin, for status().
    bool builtin = false;
};

// For the faceplate and the tests. Control threads.
struct Status {
    bool loaded = false;         // a capture is playing (or is about to)
    bool has_loudness = false;   // it carries metadata.loudness
    double trim_db = 0.0;        // the normalisation applied, 0 when off or unknown
    double capture_rate = 0.0;
    double p999_us = 0.0, max_us = 0.0;  // its load-time timing
    bool cpu_timed = false;  // on the loading thread's CPU clock; false: the wall-clock fallback
    bool builtin = false;    // what plays is the capture compiled in, not a file
    double idle = 0.0;       // the idle output taken off (CaptureSource::remove_idle), else 0
    // What plays. Not Capture: the fields above say what the slot holds.
    Voice voice = Voice::Capture;
};

// The built-in capture's `.nam` text, as compiled in: the bytes of
// plugins/native/ampcab/captures/sonora-tube-drive.nam (its card:
// brain/models/sonora-tube-drive.md).
std::string_view default_capture_bytes() noexcept;
}  // namespace amp

class Amp : public ProcessorBase {
public:
    enum class LoadResult {
        Ok,
        Deferred,  // kept; needs another latency, so it plays from the next prepare()
        Busy,      // the previous capture is not taken over yet: retry
        Refused,   // not loaded; notice() says why
    };

    // Not for the audio thread. Safe from one control thread while
    // process() runs; before prepare() the capture is timed at its own rate
    // and kept for prepare(), which times it again at the session's.
    virtual LoadResult load_capture(amp::CaptureSource source, std::string& message) = 0;
    // The same from a parsed `.nam` (ampcab/nam_file.h).
    virtual LoadResult load_nam(const ampcab::NamModel& model, std::string& message) = 0;
    // Back to no capture (the input, delayed by the latency); for the
    // plugin's amp, back to the built-in capture. Refused when that one does
    // not fit class E now: what was playing stays, notice() says why.
    virtual LoadResult clear_capture() = 0;

    // The last refusal, held until a capture loads or is cleared: what the
    // operator must see, not a passing status line. Empty when none.
    virtual std::string notice() const = 0;
    virtual amp::Status status() const = 0;

    // The cabinet's own response ("cab_box" at own): mono at `ir_rate` Hz,
    // kept across prepare(). While it plays the hand-over is AS Cab's (Busy:
    // retry). Control threads.
    virtual LoadResult load_ir(const float* ir, std::size_t frames, double ir_rate) = 0;
    // Reads a response file (cab_file.h, read_cab_ir_wav). Turns the "ir"
    // file slot on; before the amp is shared with another thread.
    using IrReader = bool (*)(const std::string& path, std::vector<float>& mono, double& rate, std::string& error);
    virtual void set_ir_reader(IrReader reader) = 0;

    // The budget a capture is held to. Before the amp is shared with
    // another thread. Class E unless a test says otherwise.
    virtual void set_budget(amp::Budget budget) = 0;
    // The clocks that timing reads (amp_timing_clock.h). Same rule as
    // set_budget; the system's unless a test injects one.
    virtual void set_timing_clock(std::shared_ptr<amp::TimingClock> clock) = 0;

protected:
    Amp(const Descriptor& d) : ProcessorBase(d) {}
};

std::unique_ptr<Amp> make_amp();
// The amp of the LV2 and VST3 bundles: the built-in capture plays until the
// "model" slot names a file (see the top of this header).
std::unique_ptr<Amp> make_amp_plugin();
// make_amp_plugin() with its "ir" file slot on: the factory of the bundles,
// in sonora_native_amp_file (ir_file.cpp) as it needs the WAV reader.
std::unique_ptr<Amp> make_amp_bundle();

}  // namespace sonora::native
