// SPDX-License-Identifier: GPL-3.0-or-later
//
// FakeEngine's loop preview (ADR-0260, protocol 88): the engine's rules with
// no sound. A start is refused while a take records or starts, for a file
// the test did not add (it does not decode) and for one longer than
// kLoopPreviewMaxSeconds at the asked tempo; one sounding ends with
// LoopPreviewEnded when stopped, replaced, played out or met by a take.
#include "sonora/api/fake_engine.h"

#include <cstdint>
#include <string>

#include "sonora/api/loop_preview.h"

namespace sonora::api::testing {

namespace {

// A faster tempo plays the loop shorter: seconds x unity / ratio, rounded up.
uint32_t stretched_seconds(uint32_t seconds, uint32_t ratio_micro) {
    const uint64_t num = static_cast<uint64_t>(seconds) * kLoopPreviewUnityRatio;
    return static_cast<uint32_t>((num + ratio_micro - 1) / ratio_micro);
}

}  // namespace

bool FakeEngine::loop_preview_command(const CommandRequest& r, std::string& why) {
    if (r.command == kCommandStopLoopPreview) {
        if (!loop_preview_.empty()) end_loop_preview(LoopPreviewEnd::Stopped);
        return true;
    }
    LoopPreviewRequest q;
    if (!parse_loop_preview_argument(r.argument, q, why)) return false;
    if (mode_ == TransportState::Recording || record_requested_) {
        why = loop_preview_recording_refusal();
        return false;
    }
    const auto file = loop_files_.find(q.path);
    if (file == loop_files_.end()) {
        why = loop_preview_undecodable_refusal(q.path, "no such file");
        return false;
    }
    const uint32_t seconds = stretched_seconds(file->second, q.ratio_micro);
    if (seconds > kLoopPreviewMaxSeconds) {
        why = loop_preview_too_long_refusal(seconds);
        return false;
    }
    if (!loop_preview_.empty()) end_loop_preview(LoopPreviewEnd::Replaced);
    loop_preview_ = q.path;
    return true;
}

void FakeEngine::finish_loop_preview() {
    if (!loop_preview_.empty()) end_loop_preview(LoopPreviewEnd::Finished);
}

void FakeEngine::loop_preview_meets_take() {
    const bool take = mode_ == TransportState::Recording || record_requested_;
    if (take && !loop_preview_.empty()) end_loop_preview(LoopPreviewEnd::Recording);
}

void FakeEngine::end_loop_preview(LoopPreviewEnd why) {
    LoopPreviewEnded ended;
    ended.why = why;
    ended.path = loop_preview_;
    loop_preview_.clear();
    post_event(to_event(ended));
}

}  // namespace sonora::api::testing
