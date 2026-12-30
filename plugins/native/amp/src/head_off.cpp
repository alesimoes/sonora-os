// SPDX-License-Identifier: GPL-3.0-or-later
//
// The amp with "head_on" off (ADR-0417 section 10): the cabinet and its
// microphone on the bare input. For every voice, those without a cabinet of
// their own too: matched is then the first partner's (cabinets::rig()).
//
// The bare input is as late as the amplifier, so the latency, the dry path and
// the host's compensation are the same with the head in and out. It is per
// channel, also under a capture, which sums its input.
#include "amp_impl.h"
#include "heads/head_rig.h"

namespace sonora::native::amp {

void AmpImpl::prepare_head_off(std::uint32_t latency) {
    const bool off = has_voices_ && value(kHeadOn) < 0.5f;
    switch_.prepare(sample_rate(), latency, !off);
    // Ready whatever the switch says: it is thrown while the audio runs.
    if (!has_voices_ || cab_active_ || value(kCab) < 0.5f) return;
    const auto choice = [this](std::uint32_t id) { return static_cast<std::uint32_t>(value(id)); };
    const cabinets::Rig r = cabinets::rig(choice(kVoice), {choice(kCabShape), choice(kCabSpeaker), choice(kCabMic)});
    const char* why = start_cabinet(r);
    if (why == nullptr || !off || !notice_.empty()) return;
    // Cleared as a voice's refusal is, by the next start_voice().
    voice_notice_ = std::string("the cabinet cannot run here; the input passes (") + why + ")";
    notice_ = voice_notice_;
    notice_is_builtin_ = false;
}

void AmpImpl::on_param(std::uint32_t index, bool jump) noexcept {
    if (index == kHeadOn) {
        switch_.set(value(kHeadOn) >= 0.5f, jump);
        rest_cabinet();  // a jump to on passes no block that would
    } else if (index == kCabLowCut || index == kCabHighCut) move_cut(index, jump);
}

void AmpImpl::mix_head_off(float* const* wet, float* const* bare, std::uint32_t frames) noexcept {
    const std::uint32_t chs = channels();
    // A head plays through the cabinet, so the two meet before it and it never
    // stops. Any other voice does not: the cabinet has the bare share alone.
    const bool shared = head_active_ || !cab_active_;
    for (std::uint32_t i = 0; i < frames; ++i) {
        const double a = switch_.next();
        for (std::uint32_t c = 0; c < chs; ++c) {
            const double amp = a * wet[c][i], rest = (1.0 - a) * bare[c][i];
            wet[c][i] = static_cast<float>(shared ? amp + rest : amp);
            bare[c][i] = static_cast<float>(rest);
        }
    }
    if (!cab_active_) return;
    play_cabinet(shared ? wet : bare, frames);
    if (shared) return;
    for (std::uint32_t c = 0; c < chs; ++c)
        for (std::uint32_t i = 0; i < frames; ++i) wet[c][i] += bare[c][i];
    rest_cabinet();  // the last block before the amplifier is alone
}

}  // namespace sonora::native::amp
