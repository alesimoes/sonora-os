// SPDX-License-Identifier: GPL-3.0-or-later
//
// The clip launcher's voices on the audio thread (ADR-0224 section 1): one
// voice per track column, sized when the session is built, started and
// stopped on the frame a launcher Transition names and summed into the
// track's strip.
//
// engine/core may not include engine/control or common/launch (ADR-0007 §1),
// so the mixer speaks plain numbers. The session's LaunchVoiceSource (in
// engine/control's contract) forwards start()/stop() here unchanged; a
// ResolvedClip's fields are LaunchVoiceClip's.
//
// Per block: begin_block(), then the block's start()/stop() calls in the
// launcher's list order, then render() for each track. A stop moves the
// sounding voice into the column's tail, which ramps it out while a start on
// the same frame ramps in, so a re-trigger is one seamless hand-over.
#pragma once

#include <atomic>
#include <cstdint>
#include <memory>

#include "sonora/rt.h"

namespace sonora {

// A cell's clip as a voice plays it: the fields of ADR-0224's ResolvedClip.
struct LaunchVoiceClip {
    // The region's model id; the reader keys its residency by it.
    std::uint64_t clip = 0;
    // Source frame heard at the clip's first frame.
    std::int64_t source_offset = 0;
    // One pass of the loop; the voice wraps back to source_offset after it.
    std::int64_t loop_frames = 0;
    float gain_db = 0.0f;
};

// Resident source audio for the launcher's voices, read on the audio thread.
// The session's implementation maps it onto the disk reader's chunk pool
// (disk_reader.h), whose prefetch keeps an assigned cell's region resident.
class LaunchClipReader {
public:
    struct Span {
        // nullptr: not resident; the voice plays `frames` of silence there
        // and counts an underrun. It never waits for the reader.
        const float* data = nullptr;
        // 1..max_frames; fewer than asked at a chunk edge.
        std::uint32_t frames = 0;
    };

    virtual ~LaunchClipReader() = default;
    // Up to `max_frames` contiguous frames of `channel` of the track's clip
    // from `source_frame` on.
    virtual Span read(std::uint32_t track, std::uint64_t clip, std::uint32_t channel,
                      std::int64_t source_frame, std::uint32_t max_frames) noexcept SONORA_RT = 0;
};

struct LaunchVoiceConfig {
    std::uint32_t tracks = 0;
    // Declick at each start and stop, in frames (matches the monitor ramp).
    std::uint32_t ramp_frames = 64;
    // Starts and stops one column takes in one block; more are counted in
    // events_dropped(). The launcher lists at most a stop and a start per
    // column per boundary.
    std::uint32_t max_events_per_block = 8;
};

class LaunchVoiceMixer {
public:
    // Off the audio thread: every voice and event slot is allocated here.
    LaunchVoiceMixer(const LaunchVoiceConfig& config, LaunchClipReader& reader);
    ~LaunchVoiceMixer();
    LaunchVoiceMixer(const LaunchVoiceMixer&) = delete;
    LaunchVoiceMixer& operator=(const LaunchVoiceMixer&) = delete;

    std::uint32_t tracks() const { return tracks_; }

    // --- audio thread ---
    // Opens a block of `frames`. A track not rendered in the previous block
    // is moved on through it silently, so its loop phase and ramps keep time.
    void begin_block(std::uint32_t frames) noexcept SONORA_RT;
    // `offset` frames into the current block. A start on a sounding column
    // stops it there first. A clip with no positive loop length is refused
    // and counted in events_dropped().
    void start(std::uint32_t track, const LaunchVoiceClip& clip, std::uint32_t offset) noexcept SONORA_RT;
    void stop(std::uint32_t track, std::uint32_t offset) noexcept SONORA_RT;
    // Adds the track's launcher audio for the current block into `out`
    // (`channels` buffers of the block's frames).
    void render(std::uint32_t track, float* const* out, std::uint32_t channels) noexcept SONORA_RT;
    bool sounding(std::uint32_t track) const noexcept SONORA_RT;

    // --- any thread, counted, never logged ---
    // Reads that found the source not resident.
    std::uint64_t underruns() const { return underruns_.load(std::memory_order_relaxed); }
    // Starts and stops refused: outside the grid, past the block, over the
    // per-block event limit, or a clip with no loop length.
    std::uint64_t events_dropped() const { return events_dropped_.load(std::memory_order_relaxed); }

    // Off the audio thread, when a session opens: every voice silent.
    void reset();

private:
    struct Player;
    struct Event;
    struct Voice;

    void push_event(std::uint32_t track, const Event& e) noexcept SONORA_RT;
    void render_voice(std::uint32_t track, float* const* out, std::uint32_t channels) noexcept SONORA_RT;
    void play_span(std::uint32_t track, Player& p, float* const* out, std::uint32_t channels,
                   std::uint32_t from, std::uint32_t to) noexcept SONORA_RT;
    void apply(Voice& v, const Event& e) noexcept SONORA_RT;
    void count_underrun() noexcept SONORA_RT;
    void count_drop() noexcept SONORA_RT;

    const std::uint32_t tracks_;
    const std::uint32_t ramp_frames_;
    const std::uint32_t max_events_;
    LaunchClipReader& reader_;
    std::unique_ptr<Voice[]> voices_;
    std::unique_ptr<Event[]> events_;
    std::uint32_t block_frames_ = 0;
    std::atomic<std::uint64_t> underruns_{0};
    std::atomic<std::uint64_t> events_dropped_{0};
};

}  // namespace sonora
