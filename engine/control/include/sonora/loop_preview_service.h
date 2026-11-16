// SPDX-License-Identifier: GPL-3.0-or-later
//
// loop.preview.start and .stop (ADR-0260, protocol 88) on the control
// thread: decodes the file, brings it to the session's rate and tempo, and
// hands it to the LoopPreviewVoice the session plays. Everything here
// allocates or reads files; none of it runs on the audio thread.
//
// The tempo (research note 2026-11-15-loop-browser, section 1): within 0.5%
// of the loop's own tempo it plays unstretched; otherwise it is played
// Varispeed (resampled, so the pitch follows the tempo). Varispeed costs
// about 0.1 s for a minute of audio, so the start is answered in its reply;
// a Rhythmic render (Rubber Band) costs seconds and is left to a worker in
// a later change.
#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <string>

#include "sonora/api/loop_preview.h"
#include "sonora/api/messages.h"
#include "sonora/loop_preview_voice.h"

namespace sonora {

// Ratios this close to unity (in millionths) play unstretched.
inline constexpr uint32_t kLoopPreviewUnstretchedBand = 5000;

// Decodes `path` into `l` and `r` (each `max_frames` long) at `rate`, played
// `ratio_micro` times as fast (api::LoopPreviewRequest::ratio_micro); mono
// goes to both sides, past two channels the first two are kept. `frames`
// is how many it wrote. False with `why` in the contract's words: a file
// that does not decode, or one longer than `max_frames` once stretched.
bool render_loop_preview(const std::string& path, uint32_t ratio_micro, uint32_t rate,
                         std::size_t max_frames, float* l, float* r, std::size_t& frames,
                         std::string& why);

class LoopPreviewService {
public:
    // The voice holds `max_seconds` of stereo at `rate`, twice.
    LoopPreviewService(uint32_t rate, uint32_t max_seconds);

    LoopPreviewVoice& voice() { return voice_; }

    // loop.preview.start's argument. `take`: a take records or is asked
    // for, which refuses it.
    bool start(const std::string& argument, bool take, std::string& why);
    // loop.preview.stop, and a session closing (Closed).
    void stop(api::LoopPreviewEnd why);
    // Every turn: an ended preview becomes its LoopPreviewEnded event.
    void follow(const std::function<void(const api::EngineEvent&)>& post);

private:
    const uint32_t rate_;
    LoopPreviewVoice voice_;
    uint32_t next_id_ = 1;
    // What each started preview plays, until its end is said.
    std::map<uint32_t, std::string> playing_;
};

}  // namespace sonora
