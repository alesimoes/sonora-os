// SPDX-License-Identifier: GPL-3.0-or-later
//
// Choosing the audio device from the interface (ADR-0248, protocol 78). The
// engine lists the devices its backend sees and moves its stream to the one
// the operator picks, while it runs: no restart, no file to edit.
//
//   Command  "audio.device.list"    no target, no argument: the engine looks
//                                   again (a device plugged in since shows)
//                                   and sends the AudioDevices event
//   Command  "audio.device.select"  no target; argument: the device id, as
//                                   the list names it ("" for the default
//                                   policy: the one USB interface)
//   Event    EventKind::AudioDevices, after each of them and at start, to
//            every client:
//              flags = AudioDeviceState
//              text  = encode_audio_devices(): the state, the device in use,
//                      the rate and period, why there is none, the last
//                      select's refusal, and every device present
//            It stands: a client that attaches later is sent the latest.
//   Capability "audio.device" in Hello::capabilities.
//
// The reply to a select says whether the stream moved; a refusal (a take
// recording, a device not present, one that would not open) is also carried
// in the event's `refused`, so the interface holds it rather than letting it
// fade with the status line. A refused or failed select keeps the device in
// use: the engine reopens the old one if the new one fails to open.
//
// Only the device moves at run time. The sample rate is the session's and
// the period is the plug-in hosts' block, both fixed for an activation, so a
// buffer change stays an EngineSettings value for the next start (ADR-0204).
//
// Not on the audio thread: everything here allocates.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "sonora/api/messages.h"

namespace sonora::api {

inline constexpr const char* kCapabilityAudioDevice = "audio.device";
inline constexpr const char* kCommandListAudioDevices = "audio.device.list";
inline constexpr const char* kCommandSelectAudioDevice = "audio.device.select";

// Far past any machine's cards; a list longer than this is cut, not refused.
inline constexpr std::size_t kMaxAudioDevices = 64;

// Append-only: the event's flags.
enum class AudioDeviceState : uint32_t {
    // No stream, or one with no capture device chosen: nothing records.
    // AudioDeviceReport::reason says why.
    None = 0,
    // The stream runs on AudioDeviceReport::current.
    Running = 1,
};
inline constexpr uint32_t kLastAudioDeviceState = static_cast<uint32_t>(AudioDeviceState::Running);

struct AudioDeviceInfo {
    std::string id;   // backend::PortInfo::device: what a select names
    uint32_t capture_channels = 0;
    uint32_t playback_channels = 0;
    bool usb = false;

    bool operator==(const AudioDeviceInfo& o) const {
        return id == o.id && capture_channels == o.capture_channels &&
               playback_channels == o.playback_channels && usb == o.usb;
    }
};

struct AudioDeviceReport {
    AudioDeviceState state = AudioDeviceState::None;
    std::string current;         // empty while state is None
    uint32_t sample_rate = 0;    // the session's
    uint32_t buffer_frames = 0;  // the running period; 0 while none runs
    std::string reason;          // why state is None; empty when Running
    std::string refused;         // the last select's refusal; empty after one that moved
    std::vector<AudioDeviceInfo> devices;
    // The running device's output names, one per output the engine opened,
    // as Hello::output_names (ADR-0265, protocol 93); empty while none runs.
    std::vector<std::string> output_names;

    bool operator==(const AudioDeviceReport& o) const {
        return state == o.state && current == o.current && sample_rate == o.sample_rate &&
               buffer_frames == o.buffer_frames && reason == o.reason && refused == o.refused &&
               devices == o.devices && output_names == o.output_names;
    }
};

// One line per record, tab-separated fields: first the state line, then one
// line per device. A control byte inside a field (a tab, a newline) is
// written as a space, so no field can split a record.
std::string encode_audio_devices(const AudioDeviceReport& report);
// False, with `why`, for text that is not a report this version writes: a
// line of the wrong shape, a number that does not parse, a state it does not
// define, a Running report with no device or a None one with no reason, or
// more than kMaxAudioDevices devices.
bool decode_audio_devices(const std::string& text, AudioDeviceReport& out, std::string& why);

EngineEvent to_event(const AudioDeviceReport& report);
// Empty when `e`, an AudioDevices event, is one this version can show; else
// why not. The wire decoder refuses what this refuses.
std::string audio_device_event_problem(const EngineEvent& e);
// False, with `why`, for another kind of event or one the above refuses.
bool from_event(const EngineEvent& e, AudioDeviceReport& out, std::string& why);

inline CommandRequest list_audio_devices_request() {
    CommandRequest r;
    r.command = kCommandListAudioDevices;
    return r;
}

inline CommandRequest select_audio_device_request(const std::string& device_id) {
    CommandRequest r;
    r.command = kCommandSelectAudioDevice;
    r.argument = device_id;
    return r;
}

}  // namespace sonora::api
