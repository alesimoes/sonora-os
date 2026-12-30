// SPDX-License-Identifier: GPL-3.0-or-later
//
// The amp's audio thread: the input summed to mono under the input gain,
// the current capture's chain, the normalisation trim, the dry path delayed
// by the latency, and the hand-over between two slots (amp.h).
#include <algorithm>
#include <cmath>

#include "amp_impl.h"
#include "sonora/cabinets/rig.h"
#include "sonora/dsp/math.h"

namespace sonora::native {

namespace {

using namespace amp;

const char* const kOffOn[] = {"off", "on"};

const char* const kVoices[] = {"capture", "glass", "tweed", "crown", "molten",
                               "razor", "brass", "crown head", "anvil", "chime",
                               "bulwark", "forge", "ember", "apex"};
const char* const kChannels[] = {"1", "2", "3"};
const char* const kModes[] = {"vintage", "modern"};
const char* const kRectifiers[] = {"silicon", "tube"};
const char* const kTubeTypes[] = {"beam tetrode", "pentode"};
const char* const kPowers[] = {"full", "half"};
const char* const kQualities[] = {"eco", "standard"};
// The catalogue's names (common/cabinets), after "matched": the head's own.
const char* const kCabShapes[] = {"matched", "4x12 slant", "4x12 straight", "4x12 oversize", "2x12 combo", "2x12 closed"};
const char* const kCabSpeakers[] = {"matched", "broad 75", "warm 25", "forward 60", "tight 20", "bell 15", "solid 100"};
const char* const kCabMics[] = {"matched", "dynamic", "ribbon", "large dynamic", "condenser"};
const char* const kCabPositions[] = {"cap", "cap edge", "cone", "mid cone", "surround"};
const char* const kCabBoxes[] = {"shape", "own", "1x12 open", "2x12 open", "4x10 open", "4x12 vintage", "4x12 modern",
                                 "8x10 bass"};
static_assert(sizeof kCabShapes / sizeof kCabShapes[0] == cabinets::kShapeCount + 1 &&
                  sizeof kCabSpeakers / sizeof kCabSpeakers[0] == cabinets::kSpeakerCount + 1 &&
                  sizeof kCabMics / sizeof kCabMics[0] == cabinets::kMicCount + 1 &&
                  sizeof kCabPositions / sizeof kCabPositions[0] == cabinets::kSpotCount,
              "the cabinet's choices and the catalogue part ways");

// A panel position, 0 to 10, as printed round the knob.
#define AMP_DIVISION(id, name) \
    {id, name, Unit::None, Taper::Linear, 0.0f, 10.0f, 5.0f, 50.0f, true, false, false, "%.1f", nullptr, 0}

const ParamInfo kParams[kParamCount] = {
    kBypassParam,
    {"input", "Input", Unit::Decibel, Taper::Linear, -24.0f, 24.0f, 0.0f, 50.0f, true, false, false, "%.1f dB", nullptr, 0},
    {"output", "Output", Unit::Decibel, Taper::Linear, -24.0f, 12.0f, 0.0f, 50.0f, true, false, false, "%.1f dB", nullptr, 0},
    {"mix", "Mix", Unit::Percent, Taper::Linear, 0.0f, 100.0f, 100.0f, 20.0f, true, false, false, "%.0f %%", nullptr, 0},
    // A step of up to kMaxTrimDb: declicked by the base, not smoothed.
    {"normalise", "Normalise", Unit::Toggle, Taper::Stepped, 0.0f, 1.0f, 1.0f, 0.0f, false, false, true, "%.0f", kOffOn, 2},
    // State version 2 (ADR-0392). Capture is the default as well as the
    // absent value: a session keeps insert values as port keys, and a port it
    // does not name stands at its default, so any other default would change
    // an old mix. The rest need no absent value: the capture ignores them.
    {"voice", "Voice", Unit::Choice, Taper::Stepped, 0.0f, 13.0f, 0.0f, 0.0f, false, true, false, "%.0f", kVoices, 14, 0.0f},
    AMP_DIVISION("gain", "Gain"),
    AMP_DIVISION("bass", "Bass"),
    AMP_DIVISION("middle", "Middle"),
    AMP_DIVISION("treble", "Treble"),
    AMP_DIVISION("presence", "Presence"),
    AMP_DIVISION("depth", "Depth"),
    AMP_DIVISION("master", "Master"),
    {"sag", "Sag", Unit::Percent, Taper::Linear, 0.0f, 100.0f, 30.0f, 50.0f, true, false, false, "%.0f %%", nullptr, 0},
    {"bright", "Bright", Unit::Toggle, Taper::Stepped, 0.0f, 1.0f, 0.0f, 0.0f, true, false, true, "%.0f", kOffOn, 2},
    {"tight", "Tight", Unit::Hertz, Taper::Log, 20.0f, 300.0f, 20.0f, 50.0f, true, false, false, "%.0f Hz", nullptr, 0},
    // At its bottom the gate is out of circuit.
    {"gate", "Gate", Unit::Decibel, Taper::Linear, -80.0f, -20.0f, -80.0f, 50.0f, true, false, false, "%.0f dB", nullptr, 0},
    // State version 3 (ADR-0417). No absent values: only the heads read them,
    // and no older state plays a head. A head opens as it is known: on its
    // second channel, with its extra stage in.
    {"channel", "Channel", Unit::Choice, Taper::Stepped, 0.0f, 2.0f, 1.0f, 0.0f, false, true, false, "%.0f", kChannels, 3},
    AMP_DIVISION("gain_2", "Gain 2"),
    AMP_DIVISION("bass_2", "Bass 2"),
    AMP_DIVISION("middle_2", "Middle 2"),
    AMP_DIVISION("treble_2", "Treble 2"),
    AMP_DIVISION("presence_2", "Presence 2"),
    AMP_DIVISION("master_2", "Master 2"),
    AMP_DIVISION("gain_3", "Gain 3"),
    AMP_DIVISION("bass_3", "Bass 3"),
    AMP_DIVISION("middle_3", "Middle 3"),
    AMP_DIVISION("treble_3", "Treble 3"),
    AMP_DIVISION("presence_3", "Presence 3"),
    AMP_DIVISION("master_3", "Master 3"),
    AMP_DIVISION("cut", "Cut"),
    {"crunch", "Crunch", Unit::Toggle, Taper::Stepped, 0.0f, 1.0f, 1.0f, 0.0f, false, true, false, "%.0f", kOffOn, 2},
    {"cascade", "Cascade", Unit::Toggle, Taper::Stepped, 0.0f, 1.0f, 1.0f, 0.0f, false, true, false, "%.0f", kOffOn, 2},
    {"boost", "Boost", Unit::Toggle, Taper::Stepped, 0.0f, 1.0f, 0.0f, 0.0f, false, true, false, "%.0f", kOffOn, 2},
    {"notch", "Notch", Unit::Toggle, Taper::Stepped, 0.0f, 1.0f, 0.0f, 0.0f, false, true, false, "%.0f", kOffOn, 2},
    {"mode", "Mode", Unit::Choice, Taper::Stepped, 0.0f, 1.0f, 1.0f, 0.0f, false, true, false, "%.0f", kModes, 2},
    {"rectifier", "Rectifier", Unit::Choice, Taper::Stepped, 0.0f, 1.0f, 0.0f, 0.0f, false, true, false, "%.0f", kRectifiers, 2},
    {"tubes", "Power tubes", Unit::Choice, Taper::Stepped, 0.0f, 1.0f, 0.0f, 0.0f, false, true, false, "%.0f", kTubeTypes, 2},
    {"power", "Power", Unit::Choice, Taper::Stepped, 0.0f, 1.0f, 0.0f, 0.0f, false, true, false, "%.0f", kPowers, 2},
    // Standard by default: it holds the aliasing bar on every head. Eco is the
    // usual factor, for CPU (ADR-0417 amendment 6).
    {"quality", "Quality", Unit::Choice, Taper::Stepped, 0.0f, 1.0f, 1.0f, 0.0f, false, true, false, "%.0f", kQualities, 2},
    // A head's cabinet, on by default: a head is never heard bare unless asked.
    // Every one restarts the amp: shape and speaker are parts of the power
    // stage's circuit, the rest of a response computed in prepare().
    {"cab", "Cabinet", Unit::Toggle, Taper::Stepped, 0.0f, 1.0f, 1.0f, 0.0f, false, true, false, "%.0f", kOffOn, 2},
    {"cab_shape", "Cabinet shape", Unit::Choice, Taper::Stepped, 0.0f, 5.0f, 0.0f, 0.0f, false, true, false, "%.0f", kCabShapes, 6},
    {"cab_speaker", "Speaker", Unit::Choice, Taper::Stepped, 0.0f, 6.0f, 0.0f, 0.0f, false, true, false, "%.0f", kCabSpeakers, 7},
    {"cab_mic", "Microphone", Unit::Choice, Taper::Stepped, 0.0f, 4.0f, 0.0f, 0.0f, false, true, false, "%.0f", kCabMics, 5},
    {"cab_position", "Mic position", Unit::Choice, Taper::Stepped, 0.0f, 4.0f, 1.0f, 0.0f, false, true, false, "%.0f", kCabPositions, 5},
    {"cab_distance", "Mic distance", Unit::None, Taper::Linear, 0.0f, 30.0f, 2.5f, 0.0f, false, true, false, "%.1f cm", nullptr, 0},
    // On, as every session from before it. Not declicked by the base: that is
    // a gap, and head_switch.h crossfades.
    {"head_on", "Head", Unit::Toggle, Taper::Stepped, 0.0f, 1.0f, 1.0f, 0.0f, true, false, false, "%.0f", kOffOn, 2},
    {"cab_mic_on", "Mic on", Unit::Toggle, Taper::Stepped, 0.0f, 1.0f, 1.0f, 0.0f, false, true, false, "%.0f", kOffOn, 2},
    // AS Cab's own response, older cabinets, cuts and conditioning. Each
    // default is what an older state played.
    {"cab_box", "Response", Unit::Choice, Taper::Stepped, 0.0f, 7.0f, 0.0f, 0.0f, false, true, false, "%.0f", kCabBoxes, 8},
    {"cab_low_cut", "Cab low cut", Unit::Hertz, Taper::Log, 20.0f, 500.0f, 20.0f, 50.0f, true, false, false, "%.0f Hz", nullptr, 0},
    {"cab_high_cut", "Cab high cut", Unit::Hertz, Taper::Log, 2000.0f, 20000.0f, 20000.0f, 50.0f, true, false, false, "%.0f Hz", nullptr, 0},
    {"cab_trim", "Trim response", Unit::Toggle, Taper::Stepped, 0.0f, 1.0f, 0.0f, 0.0f, false, true, false, "%.0f", kOffOn, 2},
    {"cab_normalise", "Normalise response", Unit::Toggle, Taper::Stepped, 0.0f, 1.0f, 0.0f, 0.0f, false, true, false, "%.0f", kOffOn, 2},
};
#undef AMP_DIVISION

// The capture's path is the file slot's state. make_amp() has the table of
// state version 1 and stays at it: its owners set those five and no more.
const Descriptor kBareDesc = {"org.sonora.amp", "AS Amp", "Amp", 1, kParams, kBaseParamCount, 1, 2, false};
const Descriptor kDesc = {"org.sonora.amp", "AS Amp", "Amp", 3, kParams, kParamCount, 1, 2, false};

}  // namespace

namespace amp {

AmpImpl::AmpImpl(bool builtin) : Amp(builtin ? kDesc : kBareDesc), has_voices_(builtin) {
    if (!builtin) return;
    auto model = std::make_shared<ampcab::NamModel>();
    std::string error;
    if (ampcab::parse_nam(default_capture_bytes(), model.get(), &error)) {
        builtin_ = std::move(model);
    } else {
        // Never met with the committed file (native_amp holds it); said, not hidden.
        notice_ = "the built-in capture cannot be read: " + error;
    }
}

double AmpImpl::phase_gain(std::uint32_t i) const noexcept {
    switch (phase_) {
    case Phase::Out: return fade_[fpos_ + i];
    case Phase::Hold: return 0.0;
    case Phase::In: return fade_[fade_len_ - (fpos_ + i)];
    case Phase::Steady: break;
    }
    return 1.0;
}

void AmpImpl::advance_phase(std::uint32_t frames) noexcept {
    if (phase_ == Phase::Steady) return;
    fpos_ += frames;
    if (fpos_ < phase_len()) return;
    fpos_ = 0;
    if (phase_ == Phase::Out) {
        Slot* old = cur_;
        cur_ = incoming_;
        // The new network starts from its prewarmed state and the
        // resamplers from silence; the hold lets them settle unheard.
        if (cur_->chain) cur_->chain->reset();
        // Cleared before the old slot is released, so a loader that takes
        // it cannot meet a stale pending.
        pending_.store(nullptr, std::memory_order_relaxed);
        idle_.store(old, std::memory_order_release);
        phase_ = Phase::Hold;
    } else if (phase_ == Phase::Hold) {
        phase_ = Phase::In;
    } else {
        phase_ = Phase::Steady;
    }
}

void AmpImpl::on_reset() noexcept {
    if (cur_ != nullptr && cur_->chain) cur_->chain->reset();
    if (voice_active_) {
        if (head_active_) head_.reset();
        else engine_.reset();
    }
    if (cab_active_) reset_cabinet();
    switch_.settle();
    std::fill(dry_.begin(), dry_.end(), 0.0f);
    dry_pos_ = 0;
}

void AmpImpl::render(const float* const* in, float* const* out, const float* const*, std::uint32_t,
                     std::uint32_t frames) noexcept {
    if (voice_active_) {
        render_voice(in, out, frames);
        return;
    }
    const std::uint32_t chs = channels();
    const float inv_chs = 1.0f / static_cast<float>(chs);
    std::uint32_t done = 0;
    while (done < frames) {
        if (phase_ == Phase::Steady) {
            Slot* n = pending_.load(std::memory_order_acquire);
            if (n != nullptr) {
                incoming_ = n;
                phase_ = Phase::Out;
                fpos_ = 0;
            }
        }
        std::uint32_t seg = frames - done;
        if (phase_ != Phase::Steady) seg = std::min(seg, phase_len() - fpos_);

        ModelChain* chain = cur_->chain.get();
        const bool plain = switch_.plain(), runs = switch_.amp_runs(), restart = switch_.take_restart();
        for (std::uint32_t i = 0; i < seg; ++i) {
            const std::uint32_t read = dry_pos_ + 1 == dry_len_ ? 0 : dry_pos_ + 1;
            const double gain = dsp::db_to_gain(smoother(kInput).next());
            float s = 0.0f;
            for (std::uint32_t c = 0; c < chs; ++c) {
                float* line = dry_.data() + static_cast<std::size_t>(c) * dry_len_;
                line[dry_pos_] = in[c][done + i];
                late_[c][i] = line[read];
                bare_[c][i] = static_cast<float>(gain * line[read]);
                s += in[c][done + i];
            }
            mono_[i] = static_cast<float>(s * inv_chs * gain);
            dry_pos_ = read;
        }
        if (plain) idle_cabinet();
        if (chain != nullptr && restart) chain->reset();
        if (chain != nullptr && runs) chain->process(mono_.data(), wet_.data(), seg);
        const float trim = value(kNormalise) >= 0.5f ? cur_->trim : 1.0f;
        if (!plain) {
            for (std::uint32_t i = 0; i < seg; ++i) {
                const double g = phase_gain(i);
                for (std::uint32_t c = 0; c < chs; ++c) {
                    const double amp = chain != nullptr ? static_cast<double>(wet_[i]) * trim : late_[c][i];
                    mixed_[c][i] = runs ? static_cast<float>(g * amp) : 0.0f;
                }
            }
            float* mixed[kMaxChannels] = {mixed_[0].data(), mixed_[1].data()};
            float* bare[kMaxChannels] = {bare_[0].data(), bare_[1].data()};
            mix_head_off(mixed, bare, seg);
        }

        for (std::uint32_t i = 0; i < seg; ++i) {
            const double g = phase_gain(i);
            const double og = dsp::db_to_gain(smoother(kOutput).next());
            const double mx = smoother(kMix).next() * 0.01;
            for (std::uint32_t c = 0; c < chs; ++c) {
                const double dry = late_[c][i];
                if (!plain) {
                    out[c][done + i] = static_cast<float>(og * ((1.0 - mx) * dry + mx * mixed_[c][i]));
                    continue;
                }
                // No capture: the wet path is the input, as late as a capture's.
                const double wet = chain != nullptr ? static_cast<double>(wet_[i]) * trim : dry;
                out[c][done + i] = static_cast<float>(og * ((1.0 - mx) * dry + mx * g * wet));
            }
        }
        done += seg;
        advance_phase(seg);
    }
}

}  // namespace amp

std::unique_ptr<Amp> make_amp() { return std::make_unique<amp::AmpImpl>(false); }
std::unique_ptr<Amp> make_amp_plugin() { return std::make_unique<amp::AmpImpl>(true); }

}  // namespace sonora::native
