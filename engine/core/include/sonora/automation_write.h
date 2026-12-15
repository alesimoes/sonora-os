// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstdint>
#include <type_traits>

namespace sonora {

// What the audio thread applied of a written parameter (ADR-0027 §3), for
// Session::take_automation_writes(). A span of `frames` frames played at
// `value` from `frame`; a span that crosses the loop's end is two. `frames`
// 0 marks where a Touch parameter was released and began its return to the
// lane, over Session::touch_return_frames(). Trivial, as RingBuffer
// clears its slots with memset: value-initialise one, `AutomationWrite w{}`.
struct AutomationWrite {
    uint64_t pass;    // the roll it belongs to, counted from 1
    // The epoch of the plan its pass began on: a Load drops the passes
    // begun before it by this, as the pass number the Load reads can be
    // the one before a roll about to begin on the old document's plan.
    uint64_t epoch;
    // The document track the plan played on `track` (PlanTrackMix::track),
    // 0 for none: a reorder or a removal applied while rolling must not
    // file the writes stamped on the old plan under the track that now
    // holds the row when they are drained (#262 review N1).
    uint64_t track_id;
    uint64_t frame;   // timeline
    uint32_t frames;
    uint32_t track;   // engine track
    uint8_t param;    // PlanAutoParam, or kWriteVolumeAdd
    // The volume's offset in dB, as its lane holds it (ADR-0373); pan -1 to
    // +1; for kWriteVolumeAdd the dB to add to the volume lane.
    float value;
};

// A Trim mode's volume write (ADR-0373 §7): `value` is the fader's movement
// in dB, added to the volume lane's offsets over the span rather than
// replacing them.
// The same number as kAutoMute, which no ride writes (ADR-0027 §10).
inline constexpr uint8_t kWriteVolumeAdd = 2;

static_assert(std::is_trivially_copyable<AutomationWrite>::value, "RingBuffer memsets its slots");
// The ring asks for 2 * 512 * (tracks + 1) of these, pre-faulted, and
// RingBuffer rounds that up to a power of two: 132,096 becomes 262,144 at
// 128 tracks, 12 MiB of locked memory (#267 review). A field more is that
// much more.
static_assert(sizeof(AutomationWrite) <= 48, "AutomationWrite grew");

}  // namespace sonora
