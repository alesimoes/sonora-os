// SPDX-License-Identifier: GPL-3.0-or-later
#include "loop_audition.h"

#include <cmath>
#include <filesystem>

#include "sonora/api/loop_preview.h"

namespace sonora::ui {

bool EngineLoopAudition::refuse(const std::string& why) {
    playing_ = false;
    refusal_ = why;
    return false;
}

bool EngineLoopAudition::start(const loops::LoopEntry& entry, double session_bpm) {
    refusal_.clear();
    note_.clear();
    if (!link_.available || !link_.available()) {
        return refuse("This engine cannot preview loops. Insert the loop and play it on a track.");
    }
    if (!std::filesystem::path(entry.path).is_absolute()) {
        return refuse("\"" + entry.name + "\" has no file to play.");
    }
    double ratio = 1.0;
    if (session_bpm > 0.0 && entry.bpm > 0.0) {
        ratio = session_bpm / entry.bpm;
        if (ratio < kMinRatio || ratio > kMaxRatio) {
            return refuse("\"" + entry.name + "\" is too far from the session tempo to preview ("
                          + std::to_string(static_cast<int>(std::lround(entry.bpm))) + " bpm against "
                          + std::to_string(static_cast<int>(std::lround(session_bpm))) + ").");
        }
        if (std::fabs(ratio - 1.0) > kAudibleRatio) {
            note_ = "Previewing \"" + entry.name + "\" at " +
                    std::to_string(static_cast<int>(std::lround(session_bpm))) + " bpm (it is " +
                    std::to_string(static_cast<int>(std::lround(entry.bpm))) +
                    "): the pitch follows the tempo.";
        }
    }
    api::LoopPreviewRequest request;
    request.path = entry.path;
    request.ratio_micro = static_cast<std::uint32_t>(std::lround(ratio * api::kLoopPreviewUnityRatio));
    pending_seq_ = link_.send(api::kCommandStartLoopPreview, api::encode_loop_preview_argument(request));
    path_ = entry.path;
    playing_ = true;
    return true;
}

void EngineLoopAudition::stop() {
    playing_ = false;
    pending_seq_ = 0;
    note_.clear();
    // Sent even when nothing seems to play: the engine answers Ok to it, and
    // the panel never has to be right about what the engine is doing.
    if (link_.send) link_.send(api::kCommandStopLoopPreview, std::string());
}

void EngineLoopAudition::onReply(std::uint64_t seq, bool ok, const std::string& message) {
    if (pending_seq_ == 0 || seq != pending_seq_) return;
    pending_seq_ = 0;
    if (!ok) {
        playing_ = false;
        refusal_ = message.empty() ? std::string("The engine refused to play the loop.") : message;
        if (link_.held) link_.held(refusal_);
        return;
    }
    if (!note_.empty() && link_.held) link_.held(note_);
    note_.clear();
}

void EngineLoopAudition::onEnded(std::uint32_t why, const std::string& path) {
    // Stopped and Replaced are answers to what this panel just did; the state
    // it holds already says so, and a late one must not end the next start.
    if (path != path_) return;
    switch (static_cast<api::LoopPreviewEnd>(why)) {
        case api::LoopPreviewEnd::Finished:
        case api::LoopPreviewEnd::Closed:
            playing_ = false;
            break;
        case api::LoopPreviewEnd::Recording:
            playing_ = false;
            if (link_.held) link_.held("The loop preview stopped: a take started.");
            break;
        case api::LoopPreviewEnd::Stopped:
        case api::LoopPreviewEnd::Replaced:
            break;
    }
}

}  // namespace sonora::ui
