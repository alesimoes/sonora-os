// SPDX-License-Identifier: GPL-3.0-or-later
//
// Everything but construction and reset() runs on the audio thread: no
// allocation, lock, log or throw. A source frame that is not resident is
// silence and a counted underrun; a voice never waits for the disk reader.
#include "sonora/launch_voice_mixer.h"

#include <algorithm>
#include <cmath>

namespace sonora {

enum class LaunchRamp : std::uint8_t { None, In, Out };

struct LaunchVoiceMixer::Player {
    bool active = false;
    std::uint64_t clip = 0;
    std::int64_t source_offset = 0;
    std::int64_t loop_frames = 0;
    // Frames into the current loop pass, always below loop_frames.
    std::int64_t pos = 0;
    float gain = 1.0f;
    LaunchRamp ramp = LaunchRamp::None;
    std::uint32_t ramp_pos = 0;
};

struct LaunchVoiceMixer::Event {
    bool start = false;
    std::uint32_t offset = 0;
    LaunchVoiceClip clip;
};

// `tail` holds the voice a stop ramps out, so the column's next start can
// ramp in on the same frame without cutting it.
struct LaunchVoiceMixer::Voice {
    Player main;
    Player tail;
    std::uint32_t event_count = 0;
    // Rendered since the last begin_block(); a new session counts as rendered.
    bool rendered = true;
};

namespace {

// Ramp in: frame k at (k + 1) / R, so the start frame is already heard and
// the ramp reaches unity on its last frame. Ramp out: (R - 1 - k) / R, so an
// out and an in begun on the same frame sum to unity: a re-trigger of the
// same audio is heard as no edge at all.
float ramp_gain(LaunchRamp ramp, std::uint32_t k, std::uint32_t frames) noexcept SONORA_RT {
    if (ramp == LaunchRamp::None) return 1.0f;
    if (k >= frames) return ramp == LaunchRamp::In ? 1.0f : 0.0f;
    const float r = static_cast<float>(frames);
    return ramp == LaunchRamp::In ? static_cast<float>(k + 1) / r
                                  : static_cast<float>(frames - 1 - k) / r;
}

}  // namespace

LaunchVoiceMixer::LaunchVoiceMixer(const LaunchVoiceConfig& config, LaunchClipReader& reader)
    : tracks_(config.tracks),
      ramp_frames_(config.ramp_frames),
      max_events_(std::max<std::uint32_t>(config.max_events_per_block, 1)),
      reader_(reader),
      voices_(new Voice[config.tracks == 0 ? 1 : config.tracks]),
      events_(new Event[static_cast<std::size_t>(config.tracks == 0 ? 1 : config.tracks) *
                        std::max<std::uint32_t>(config.max_events_per_block, 1)]) {}

LaunchVoiceMixer::~LaunchVoiceMixer() = default;

void LaunchVoiceMixer::reset() {
    for (std::uint32_t t = 0; t < tracks_; ++t) voices_[t] = Voice{};
    block_frames_ = 0;
    underruns_.store(0, std::memory_order_relaxed);
    events_dropped_.store(0, std::memory_order_relaxed);
}

void LaunchVoiceMixer::count_underrun() noexcept SONORA_RT {
    underruns_.fetch_add(1, std::memory_order_relaxed);
}

void LaunchVoiceMixer::count_drop() noexcept SONORA_RT {
    events_dropped_.fetch_add(1, std::memory_order_relaxed);
}

void LaunchVoiceMixer::begin_block(std::uint32_t frames) noexcept SONORA_RT {
    for (std::uint32_t t = 0; t < tracks_; ++t) {
        // Its events carry the previous block's offsets: play them out first.
        if (!voices_[t].rendered) render_voice(t, nullptr, 0);
        voices_[t].rendered = false;
    }
    block_frames_ = frames;
}

void LaunchVoiceMixer::push_event(std::uint32_t track, const Event& e) noexcept SONORA_RT {
    if (track >= tracks_ || e.offset >= block_frames_) {
        count_drop();
        return;
    }
    Voice& v = voices_[track];
    if (v.event_count >= max_events_) {
        count_drop();
        return;
    }
    Event* slots = &events_[static_cast<std::size_t>(track) * max_events_];
    slots[v.event_count] = e;
    // The launcher lists a column's transitions in frame order; one out of
    // order lands on the previous one's frame rather than reaching back.
    if (v.event_count > 0)
        slots[v.event_count].offset = std::max(e.offset, slots[v.event_count - 1].offset);
    ++v.event_count;
}

void LaunchVoiceMixer::start(std::uint32_t track, const LaunchVoiceClip& clip,
                             std::uint32_t offset) noexcept SONORA_RT {
    if (clip.loop_frames <= 0) {
        count_drop();
        return;
    }
    Event e;
    e.start = true;
    e.offset = offset;
    e.clip = clip;
    push_event(track, e);
}

void LaunchVoiceMixer::stop(std::uint32_t track, std::uint32_t offset) noexcept SONORA_RT {
    Event e;
    e.offset = offset;
    push_event(track, e);
}

bool LaunchVoiceMixer::sounding(std::uint32_t track) const noexcept SONORA_RT {
    return track < tracks_ && (voices_[track].main.active || voices_[track].tail.active);
}

void LaunchVoiceMixer::apply(Voice& v, const Event& e) noexcept SONORA_RT {
    if (v.main.active) {
        // A newer stop replaces a tail still ramping: at most ramp_frames of
        // it are cut, and only when a column is stopped twice that fast.
        v.tail = v.main;
        v.main.active = false;
        // Out from the level the voice has reached, not from unity, when it
        // is stopped while still ramping in.
        const std::uint32_t reached =
            v.tail.ramp == LaunchRamp::In ? std::min(v.tail.ramp_pos, ramp_frames_) : ramp_frames_;
        v.tail.ramp = LaunchRamp::Out;
        v.tail.ramp_pos = ramp_frames_ - reached;
        if (v.tail.ramp_pos >= ramp_frames_) v.tail.active = false;
    }
    if (!e.start) return;
    Player& p = v.main;
    p.active = true;
    p.clip = e.clip.clip;
    p.source_offset = e.clip.source_offset;
    p.loop_frames = e.clip.loop_frames;
    p.pos = 0;
    p.gain = std::pow(10.0f, e.clip.gain_db / 20.0f);
    p.ramp = ramp_frames_ > 0 ? LaunchRamp::In : LaunchRamp::None;
    p.ramp_pos = 0;
}

void LaunchVoiceMixer::play_span(std::uint32_t track, Player& p, float* const* out,
                                 std::uint32_t channels, std::uint32_t from,
                                 std::uint32_t to) noexcept SONORA_RT {
    std::uint32_t i = from;
    while (p.active && i < to) {
        std::uint32_t n = to - i;
        const std::int64_t to_wrap = p.loop_frames - p.pos;
        if (static_cast<std::int64_t>(n) > to_wrap) n = static_cast<std::uint32_t>(to_wrap);
        if (p.ramp == LaunchRamp::Out) n = std::min(n, ramp_frames_ - p.ramp_pos);

        for (std::uint32_t ch = 0; out != nullptr && ch < channels; ++ch) {
            float* dst = out[ch] + i;
            std::uint32_t done = 0;
            while (done < n) {
                const LaunchClipReader::Span s =
                    reader_.read(track, p.clip, ch, p.source_offset + p.pos + done, n - done);
                const std::uint32_t m = std::min(std::max<std::uint32_t>(s.frames, 1), n - done);
                if (s.data == nullptr) {
                    count_underrun();
                } else {
                    for (std::uint32_t k = 0; k < m; ++k)
                        dst[done + k] +=
                            s.data[k] * p.gain * ramp_gain(p.ramp, p.ramp_pos + done + k, ramp_frames_);
                }
                done += m;
            }
        }

        p.pos += n;
        if (p.pos >= p.loop_frames) p.pos = 0;
        if (p.ramp != LaunchRamp::None) {
            p.ramp_pos += n;
            if (p.ramp_pos >= ramp_frames_) {
                if (p.ramp == LaunchRamp::Out) p.active = false;
                p.ramp = LaunchRamp::None;
            }
        }
        i += n;
    }
}

void LaunchVoiceMixer::render_voice(std::uint32_t track, float* const* out,
                                    std::uint32_t channels) noexcept SONORA_RT {
    Voice& v = voices_[track];
    const Event* slots = &events_[static_cast<std::size_t>(track) * max_events_];
    std::uint32_t at = 0;
    for (std::uint32_t e = 0; e < v.event_count; ++e) {
        play_span(track, v.main, out, channels, at, slots[e].offset);
        play_span(track, v.tail, out, channels, at, slots[e].offset);
        apply(v, slots[e]);
        at = slots[e].offset;
    }
    play_span(track, v.main, out, channels, at, block_frames_);
    play_span(track, v.tail, out, channels, at, block_frames_);
    v.event_count = 0;
    v.rendered = true;
}

void LaunchVoiceMixer::render(std::uint32_t track, float* const* out,
                              std::uint32_t channels) noexcept SONORA_RT {
    if (track >= tracks_ || voices_[track].rendered) return;
    render_voice(track, out, channels);
}

}  // namespace sonora
