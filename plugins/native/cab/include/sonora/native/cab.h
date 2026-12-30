// SPDX-License-Identifier: GPL-3.0-or-later
//
// Cabinet (ADR-0011 stage N3, §4.3): a mono impulse response convolved with
// the input by the zero-latency partitioned convolver of common/dsp
// (Gardner 1995, Wefers 2015: see convolver.h), the same response on every
// channel. Latency is 0, so the cabinet adds nothing to delay compensation.
//
// The response is data, not a parameter. It is loaded by a control thread,
// never the audio thread:
// - load_ir() takes samples and their rate, resamples them to the session
//   rate (a Kaiser-windowed sinc, offline), transforms them into the idle
//   one of two kernels and hands that over with a release store. The audio
//   thread takes it with an acquire load at a block boundary, fades the
//   wet path out over kFadeMs, swaps, holds it at zero for one partition
//   (the old kernel's tail for the block in flight), and fades in. It returns the old
//   kernel to the idle slot; nothing is allocated or freed in process().
//   A load while the previous one is still being taken over returns Busy
//   (retry on the next control tick): the audio thread may be reading the
//   other kernel, and a kernel it may read is never set().
// - Why a dip and not a crossfade of two outputs: a second output needs a
//   second convolver with the input history of the first, i.e. twice the
//   cost all the time, or an incomplete tail during the fade. A response
//   that changes is a deliberate edit; about 2 x kFadeMs + 3 ms of dip is inaudible as a
//   click and the old tail is not carried into the new response.
// - Responses longer than kMaxSeconds are cut and faded over their last
//   10 ms (LoadResult::Truncated). Before any response is loaded the
//   cabinet from make_cab() is a unit impulse.
//
// The response is also the cabinet's one file slot, "ir" (native/files.h,
// ADR-0029 §6): a plugin state carries its path, the host places the file,
// and files()->load() reads it on a control thread through the reader that
// make_cab_plugin() (cab_file.h) installs. A cab from make_cab() has no
// reader and so no slot: the neutral build has no WAV reader. Loading an
// empty path puts the default back: the built-in response, or the unit
// impulse of a cabinet made without it.
//
// "Trim" and "Normalise" (state version 2, both off by default) condition
// the loaded response with dsp/ir_prepare.h: Trim drops the leading and
// trailing near-silence (a fixed delay the player would hear), Normalise
// scales to unit energy. They apply to the response as recorded, which the
// cab keeps, so they take effect at the next prepare() (`reconfigures`: the
// plugin bridge re-prepares) and need no file read. A version 1 state has
// neither key: both load as off, so an old session sounds exactly as it did.
//
// The plugin's cabinet, make_cab_plugin(), is never a unit impulse: with no
// file in the slot it plays the built-in response (cab_builtin.cpp, a
// loudspeaker model synthesised in the source: no file, no recording), so
// the insert is a cabinet the moment it is added. make_cab_builtin() is the
// same without the file reader, for the neutral build. A state that names a
// file plays that file, as before; an empty path goes back to the built-in
// response, and builtin() says which is heard. Trim and Normalise act on it
// as on a file. make_cab() keeps the unit impulse, for a processor that owns
// a cabinet and brings its own response (Tone Match).
//
// State version 3 (ADR-0392), the plugin's cabinet only: "cabinet" chooses
// between Own, which is all of the above and the default, and six cabinets
// computed in the source (src/cab_voices.h) with a microphone ("mic") and
// its place on the cone ("position"). Those three rebuild the response in
// prepare(), like Trim and Normalise, which do not act on a computed
// cabinet: its level is set already. A file loaded while one plays is kept
// for Own. "low_cut" and "high_cut" filter the cabinet's sound, whichever it
// is, and at their end stops are out of circuit, bit for bit. make_cab() has
// the first five parameters only.
//
// State version 4 (ADR-0417) appends five cabinets to "cabinet" that are a
// shape: the speaker in them is a choice of its own ("speaker", Matched for the
// usual one), the microphone may be a condenser, stand at five places and at a
// "distance", and all of it is computed from their published figures
// (src/cab_model.h). The older six cabinets do not have a speaker or a
// distance and ignore both.
#pragma once

#include <cstddef>
#include <memory>
#include <string>
#include <vector>

#include "sonora/native/processor_base.h"

namespace sonora::native {

namespace cab {
enum : std::uint32_t {
    kBypass = 0,
    kOutput,
    kMix,
    kTrim,       // state version 2
    kNormalise,  // state version 2
    kBaseParamCount,  // make_cab() ends here
    // State version 3.
    kCabinet = kBaseParamCount,
    kMic,
    kPosition,
    kLowCut,
    kHighCut,
    // State version 4 (ADR-0417).
    kSpeaker,
    kDistance,
    kParamCount,
};
constexpr double kMaxSeconds = 1.0;
constexpr double kFadeMs = 4.0;
// The built-in response (cab_builtin.cpp): mono, at kBuiltinRate, 0 dB at
// 1 kHz. Not real-time: it allocates and designs six filters.
constexpr double kBuiltinRate = 96000.0;
std::vector<float> builtin_response();
}  // namespace cab

class Cab : public ProcessorBase {
public:
    enum class LoadResult {
        Ok,
        Truncated,    // loaded, cut to kMaxSeconds
        Busy,         // the previous load is not taken over yet: retry
        Invalid,      // empty, non-finite beyond use, or a bad rate
    };

    // Not for the audio thread. Safe to call from one control thread while
    // process() runs; before prepare() it is kept and applied by prepare().
    // `ir` is mono at `ir_rate` Hz.
    virtual LoadResult load_ir(const float* ir, std::size_t frames, double ir_rate) = 0;

    // Reads the file of the "ir" slot into a Cab (load_cab_ir_wav is one).
    using IrReader = LoadResult (*)(Cab& cab, const std::string& path, std::string& error);
    // Turns the file slot on. Before the cab is shared with another thread.
    virtual void set_ir_reader(IrReader reader) = 0;

    // Back to the response a cabinet with nothing loaded plays. Ok, or Busy
    // as load_ir(). Control threads.
    virtual LoadResult clear_ir() = 0;

    // For an owner that leaves process() uncalled for a while (AS Amp with its
    // cabinet resting): a waiting response is taken over at once, with no dip,
    // as nothing is heard. Without it the next load stays Busy. Audio thread.
    virtual void take_pending() noexcept SONORA_RT = 0;

    // True while the built-in response is the one held (nothing loaded into a
    // cabinet made with it). Control threads.
    virtual bool builtin() const = 0;

protected:
    Cab(const Descriptor& d) : ProcessorBase(d) {}
};

std::unique_ptr<Cab> make_cab();
// A cabinet that plays the built-in response until one is loaded.
std::unique_ptr<Cab> make_cab_builtin();

// make_cab_builtin() with its "ir" file slot on: files()->load() reads a WAV
// through load_cab_ir_wav(). The factory of the LV2 and VST3 bundles, whose
// state carries the response's path. Defined in sonora_native_cab_file (cab_file.cpp),
// not in this library, which has no WAV reader.
std::unique_ptr<Cab> make_cab_plugin();

class ResponseModel;
// The panel's curve (src/cab_response.cpp).
const ResponseModel* cab_response() noexcept;

}  // namespace sonora::native
