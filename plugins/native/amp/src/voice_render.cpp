// SPDX-License-Identifier: GPL-3.0-or-later
//
// The amp while a voice plays (ADR-0392): the parameters turned into the
// engine's knobs, the wet path in chunks short enough for them to move
// smoothly, and the dry path delayed by the voice's latency. A head is a rig
// (ADR-0417 section 9): its speaker loads it and its cabinet follows it.
#include <algorithm>

#include "amp_impl.h"
#include "heads/head_rig.h"
#include "sonora/dsp/math.h"

namespace sonora::native::amp {

static_assert(static_cast<std::uint32_t>(Voice::Molten) == kVoiceCount, "a Voice without a VoiceSpec");
static_assert(static_cast<std::uint32_t>(Voice::Razor) == kFirstHead &&
                  static_cast<std::uint32_t>(Voice::Apex) == kFirstHead + kHeadCount - 1,
              "a head without an entry in kHeads");
static_assert(HeadEngine::kChunk == VoiceEngine::kChunk && HeadEngine::kMaxChannels == VoiceEngine::kMaxChannels,
              "render_voice() cuts one size of chunk");

bool AmpImpl::start_voice(std::uint32_t& latency) {
    voice_active_ = head_active_ = cab_active_ = false;
    // An earlier start's refusal is over, whatever plays now.
    if (!voice_notice_.empty() && notice_ == voice_notice_) notice_.clear();
    voice_notice_.clear();
    if (!has_voices_) return false;
    const auto voice = static_cast<std::uint32_t>(value(kVoice));
    if (voice == 0) return false;
    const bool head = voice >= kFirstHead;
    const char* why = nullptr;
    if (head) why = start_head(voice);
    else if (!engine_.prepare(voice, sample_rate(), channels())) why = "";
    if (why != nullptr) {
        // Held, and the capture plays instead of nothing: a head is never
        // played into a resistor or without the cabinet asked for.
        voice_notice_ = "this voice cannot run here; the capture plays instead";
        if (*why != '\0') voice_notice_ += std::string(" (") + why + ")";
        notice_ = voice_notice_;
        notice_is_builtin_ = false;
        return false;
    }
    voice_active_ = true;
    status_.voice = static_cast<Voice>(voice);
    head_active_ = head;
    if (head) {
        head_.set_knobs(head_knobs_after(0), true);
        latency = head_.latency();
    } else {
        engine_.set_knobs(knobs_after(0), true);
        latency = engine_.latency();
    }
    return true;
}

const char* AmpImpl::start_head(std::uint32_t voice) {
    const auto on = [this](std::uint32_t id) { return value(id) >= 0.5f; };
    HeadSwitches s;
    s.channel = static_cast<std::uint32_t>(value(kChannel));
    s.crunch = on(kCrunch);
    s.cascade = on(kCascade);
    s.boost = on(kBoost);
    s.notch = on(kNotch);
    s.modern = on(kMode);
    s.tube_rectifier = on(kRectifier);
    s.pentodes = on(kTubes);
    s.half_power = on(kPower);
    const auto choice = [this](std::uint32_t id) { return static_cast<std::uint32_t>(value(id)); };
    const cabinets::Rig r = cabinets::rig(voice, {choice(kCabShape), choice(kCabSpeaker), choice(kCabMic)});
    const char* why = "";
    const HeadSpec spec = loaded_head(voice, s, r, &why);
    if (spec.cells == 0) return why;
    if (!head_.prepare(spec, on(kQuality) ? HeadQuality::Standard : HeadQuality::Eco, sample_rate(), channels()))
        return head_.error();
    // "cab" off takes the response out, never the load.
    if (!on(kCab)) return nullptr;
    if (!cab_.prepare(cab_setup(r, choice(kCabPosition), value(kCabDistance), on(kCabMicOn)), sample_rate(), channels()))
        return cab_.error();
    cab_active_ = true;
    return nullptr;
}

HeadKnobs AmpImpl::head_knobs_after(std::uint32_t frames) noexcept {
    // In the order of HeadKnob; Bright, the last, is a switch.
    static constexpr std::uint32_t kFrom[] = {
        kGain,  kBass,  kMiddle,  kTreble,  kPresence,  kMaster,  kGain2, kBass2, kMiddle2, kTreble2,
        kPresence2, kMaster2, kGain3, kBass3, kMiddle3, kTreble3, kPresence3, kMaster3, kDepth, kCut};
    static_assert(sizeof kFrom / sizeof kFrom[0] == kHeadKnobCount - 1, "a HeadKnob without its parameter");
    HeadKnobs k;
    for (std::uint32_t i = 0; i < kHeadKnobCount - 1; ++i) k.pos[i] = 0.1 * smoother(kFrom[i]).advance(frames);
    k.pos[at(HeadKnob::Bright)] = value(kBright) >= 0.5f ? 1.0 : 0.0;
    k.sag = smoother(kSag).advance(frames);
    k.tight_hz = smoother(kTight).advance(frames);
    k.gate_db = smoother(kGate).advance(frames);
    return k;
}

VoiceKnobs AmpImpl::knobs_after(std::uint32_t frames) noexcept {
    VoiceKnobs k;
    k.gain = smoother(kGain).advance(frames);
    k.bass = smoother(kBass).advance(frames);
    k.middle = smoother(kMiddle).advance(frames);
    k.treble = smoother(kTreble).advance(frames);
    k.presence = smoother(kPresence).advance(frames);
    k.depth = smoother(kDepth).advance(frames);
    k.master = smoother(kMaster).advance(frames);
    k.sag = smoother(kSag).advance(frames);
    k.tight_hz = smoother(kTight).advance(frames);
    k.gate_db = smoother(kGate).advance(frames);
    k.bright = value(kBright) >= 0.5f;
    return k;
}

void AmpImpl::render_voice(const float* const* in, float* const* out, std::uint32_t frames) noexcept {
    const std::uint32_t chs = channels();
    float wet[VoiceEngine::kMaxChannels][VoiceEngine::kChunk];
    float late[VoiceEngine::kMaxChannels][VoiceEngine::kChunk], bare[VoiceEngine::kMaxChannels][VoiceEngine::kChunk];
    float* io[VoiceEngine::kMaxChannels] = {wet[0], wet[1]};
    float* rest[VoiceEngine::kMaxChannels] = {bare[0], bare[1]};
    for (std::uint32_t done = 0; done < frames;) {
        const std::uint32_t n = std::min(VoiceEngine::kChunk, frames - done);
        const bool plain = switch_.plain(), runs = switch_.amp_runs(), restart = switch_.take_restart();
        for (std::uint32_t i = 0; i < n; ++i) {
            const double g = dsp::db_to_gain(smoother(kInput).next());
            const std::uint32_t read = dry_pos_ + 1 == dry_len_ ? 0 : dry_pos_ + 1;
            for (std::uint32_t c = 0; c < chs; ++c) {
                float* line = dry_.data() + static_cast<std::size_t>(c) * dry_len_;
                line[dry_pos_] = in[c][done + i];
                late[c][i] = line[read];
                bare[c][i] = static_cast<float>(g * line[read]);
                wet[c][i] = static_cast<float>(g * in[c][done + i]);
            }
            dry_pos_ = read;
        }
        // The knobs' ramps go on while the amplifier is out.
        if (head_active_) {
            const HeadKnobs k = head_knobs_after(n);
            if (restart) head_.reset();
            if (runs) {
                head_.set_knobs(k, restart);
                head_.process(io, n);
            }
        } else {
            const VoiceKnobs k = knobs_after(n);
            if (restart) engine_.reset();
            if (runs) {
                engine_.set_knobs(k, restart);
                engine_.process(io, n);
            }
        }
        if (!plain) mix_head_off(io, rest, n);
        else if (head_active_ && cab_active_) cab_.process(io, n);
        for (std::uint32_t i = 0; i < n; ++i) {
            const double og = dsp::db_to_gain(smoother(kOutput).next());
            const double mx = smoother(kMix).next() * 0.01;
            for (std::uint32_t c = 0; c < chs; ++c) {
                const double dry = late[c][i];
                out[c][done + i] = static_cast<float>(og * ((1.0 - mx) * dry + mx * wet[c][i]));
            }
        }
        done += n;
    }
}

}  // namespace sonora::native::amp
