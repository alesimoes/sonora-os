// SPDX-License-Identifier: GPL-3.0-or-later
//
// Auditioning a loop from the Loops panel (ADR-0260, protocol 88). The
// interface and the engine are separate processes (ADR-0007), so the sound
// is the engine's: the panel asks, the engine plays one preview voice.
//
//   Command  "loop.preview.start"  no target; argument:
//                                  encode_loop_preview_argument(): the
//                                  file, the linear gain and the tempo ratio
//                                  (session bpm / loop bpm). A start while a
//                                  preview plays replaces it (that one ends
//                                  Replaced).
//   Command  "loop.preview.stop"   no target, no argument; Ok with nothing
//                                  playing too, so a panel never has to know
//   Event    EventKind::LoopPreviewEnded, when the preview stops sounding:
//              flags = LoopPreviewEnd, why it stopped
//              text  = the file it was playing
//            Not standing: a client attaching later is sent none.
//   Capability "loop.preview" in Hello::capabilities; the commands are
//   installed only beside it.
//
// The reply to a start carries the refusal the operator must see, in the
// engine's words: a take recording (a take must not be disturbed), a file
// that does not decode, one longer than kLoopPreviewMaxSeconds once
// stretched. The engine decodes and stretches on its disk thread BEFORE the
// voice starts, so the audio thread only reads a preallocated buffer.
//
// Not on the audio thread: everything here allocates.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

#include "sonora/api/messages.h"

namespace sonora::api {

inline constexpr const char* kCapabilityLoopPreview = "loop.preview";
inline constexpr const char* kCommandStartLoopPreview = "loop.preview.start";
inline constexpr const char* kCommandStopLoopPreview = "loop.preview.stop";

// The preview buffer the engine preallocates: 60 s of stereo at the session
// rate. A loop longer than this after stretching is refused, not cut.
inline constexpr uint32_t kLoopPreviewMaxSeconds = 60;
// Integers on the wire, so no locale's decimal point can misread them.
// Gain in thousandths (1000 = unity); past 4x is a typo, not a choice.
inline constexpr uint32_t kLoopPreviewUnityGain = 1000;
inline constexpr uint32_t kLoopPreviewMaxGain = 4000;
// Tempo ratio in millionths (1000000 = the loop's own tempo). Past a quarter
// or four times it the stretch is no longer a preview of the loop.
inline constexpr uint32_t kLoopPreviewUnityRatio = 1000000;
inline constexpr uint32_t kLoopPreviewMinRatio = 250000;
inline constexpr uint32_t kLoopPreviewMaxRatio = 4000000;
inline constexpr std::size_t kLoopPreviewMaxPath = 4096;

// Append-only: LoopPreviewEnded's flags.
enum class LoopPreviewEnd : uint32_t {
    Finished = 0,   // played to its end
    Stopped = 1,    // loop.preview.stop
    Replaced = 2,   // another loop.preview.start
    Recording = 3,  // a take started; the preview never plays under one
    Closed = 4,     // the session closed or another opened
};
inline constexpr uint32_t kLastLoopPreviewEnd = static_cast<uint32_t>(LoopPreviewEnd::Closed);

struct LoopPreviewRequest {
    std::string path;        // absolute; the engine opens it
    uint32_t gain_milli = kLoopPreviewUnityGain;    // linear gain x 1000
    uint32_t ratio_micro = kLoopPreviewUnityRatio;  // session bpm / loop bpm x 1e6

    bool operator==(const LoopPreviewRequest& o) const {
        return path == o.path && gain_milli == o.gain_milli && ratio_micro == o.ratio_micro;
    }
};

struct LoopPreviewEnded {
    LoopPreviewEnd why = LoopPreviewEnd::Finished;
    std::string path;
};

// "gain_milli<TAB>ratio_micro<TAB>path", decimal; the path last, so nothing
// in it can shift a field.
std::string encode_loop_preview_argument(const LoopPreviewRequest& r);
// False, with `why`, for an argument this version does not write: a field
// missing, a number that does not parse or is out of range, an empty or
// relative path, a control byte in the path, a path past kLoopPreviewMaxPath.
bool parse_loop_preview_argument(const std::string& argument, LoopPreviewRequest& out,
                                 std::string& why);

// The refusals both engines word the same, so the panel and its tests match.
std::string loop_preview_recording_refusal();
std::string loop_preview_too_long_refusal(uint32_t seconds);  // rounded up
std::string loop_preview_undecodable_refusal(const std::string& path, const std::string& cause);

EngineEvent to_event(const LoopPreviewEnded& ended);
// Empty when `e`, a LoopPreviewEnded event, is one this version can show;
// else why not. The wire decoder refuses what this refuses.
std::string loop_preview_event_problem(const EngineEvent& e);
// False, with `why`, for another kind of event or one the above refuses.
bool from_event(const EngineEvent& e, LoopPreviewEnded& out, std::string& why);

inline CommandRequest start_loop_preview_request(const LoopPreviewRequest& r) {
    CommandRequest c;
    c.command = kCommandStartLoopPreview;
    c.argument = encode_loop_preview_argument(r);
    return c;
}

inline CommandRequest stop_loop_preview_request() {
    CommandRequest c;
    c.command = kCommandStopLoopPreview;
    return c;
}

}  // namespace sonora::api
