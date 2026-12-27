// SPDX-License-Identifier: GPL-3.0-or-later
//
// Choosing the device the outputs play through (ADR-0248, amendment of
// 2026-12-27), apart from the one the engine records from: headphones beside
// an interface, or beside the laptop's own microphone.
//
//   Command  "audio.output.select"  no target; argument: the device id, as the
//                                   AudioDevices list names it (one with
//                                   playback channels); "@system" for the
//                                   output the desktop's sound settings name,
//                                   followed as it changes; or "", the
//                                   default: the USB interface recorded from,
//                                   else the desktop's output
//   Event    EventKind::AudioOutput, after a select, at start and whenever
//            the device in use changes, to every client: `text` is
//            encode_audio_output(), flags 0. It stands: a client that
//            attaches later is sent the latest.
//   Capability "audio.output" in Hello::capabilities. Without it neither is
//            there.
//
// The choice is kept for the next start. When the chosen device goes away the
// engine plays through the default one, and goes back to the chosen one when
// it returns, but never during a take.
//
// Not on the audio thread: everything here allocates.
#pragma once

#include <string>

#include "sonora/api/messages.h"

namespace sonora::api {

inline constexpr const char* kCapabilityAudioOutput = "audio.output";
inline constexpr const char* kCommandSelectAudioOutput = "audio.output.select";
inline constexpr const char* kAudioOutputSystem = "@system";

struct AudioOutputReport {
    std::string chosen;    // the operator's choice; empty: the default
    std::string current;   // what the outputs play through; empty: nothing known
    std::string refused;   // the last select's refusal, until one is taken

    bool operator==(const AudioOutputReport& o) const {
        return chosen == o.chosen && current == o.current && refused == o.refused;
    }
};

// Three tab-separated fields; a control byte in one is written as a space.
std::string encode_audio_output(const AudioOutputReport& report);
bool decode_audio_output(const std::string& text, AudioOutputReport& out, std::string& why);

EngineEvent to_event(const AudioOutputReport& report);
// Empty when `e`, an AudioOutput event, is one this version can show; else
// why not. The wire decoder refuses what this refuses.
std::string audio_output_event_problem(const EngineEvent& e);
// False, with `why`, for another kind of event or one the above refuses.
bool from_event(const EngineEvent& e, AudioOutputReport& out, std::string& why);

inline CommandRequest select_audio_output_request(const std::string& device_id) {
    CommandRequest r;
    r.command = kCommandSelectAudioOutput;
    r.argument = device_id;
    return r;
}

}  // namespace sonora::api
