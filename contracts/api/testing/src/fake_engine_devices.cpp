// SPDX-License-Identifier: GPL-3.0-or-later
//
// FakeEngine's audio device (ADR-0248, protocol 78): two fixed devices, the
// UMC1820 in use. audio.device.list announces them; audio.device.select
// moves to a present device with inputs and refuses anything else with the
// engine's words, the refusal carried in the AudioDevices event as well.
#include "sonora/api/fake_engine.h"

#include <string>

#include "sonora/api/audio_device.h"
#include "sonora/api/audio_output.h"

namespace sonora::api::testing {

namespace {

const char* const kFakeUsbDevice = "UMC1820 Pro";

AudioDeviceReport fake_devices(const std::string& current, const std::string& refused) {
    AudioDeviceReport r;
    r.state = AudioDeviceState::Running;
    r.current = current;
    r.sample_rate = 48000;
    r.buffer_frames = 128;
    r.refused = refused;
    r.devices = {{kFakeUsbDevice, 18, 20, true}, {"Built-in Audio Pro", 2, 2, false}};
    return r;
}

}  // namespace

bool FakeEngine::audio_device_command(const CommandRequest& r, std::string& why) {
    if (audio_device_.empty()) audio_device_ = kFakeUsbDevice;
    if (r.command == kCommandListAudioDevices) {
        post_event(to_event(fake_devices(audio_device_, audio_device_refused_)));
        return true;
    }
    const std::string wanted = r.argument.empty() ? std::string(kFakeUsbDevice) : r.argument;
    bool present = false;
    for (const AudioDeviceInfo& d : fake_devices(audio_device_, "").devices) {
        present = present || (d.id == wanted && d.capture_channels > 0);
    }
    if (!present) {
        why = "\"" + wanted + "\" is not connected; refresh the list";
        audio_device_refused_ = why;
    } else {
        audio_device_ = wanted;
        audio_device_refused_.clear();
    }
    post_event(to_event(fake_devices(audio_device_, audio_device_refused_)));
    return present;
}

bool FakeEngine::audio_output_command(const CommandRequest& r, std::string& why) {
    if (audio_device_.empty()) audio_device_ = kFakeUsbDevice;
    AudioOutputReport out;
    const bool follow = r.argument == kAudioOutputSystem;
    bool present = r.argument.empty() || follow;
    for (const AudioDeviceInfo& d : fake_devices(audio_device_, "").devices) {
        present = present || (d.id == r.argument && d.playback_channels > 0);
    }
    if (present) {
        audio_output_ = r.argument;
    } else {
        why = "\"" + r.argument + "\" is not connected; refresh the list";
        out.refused = why;
    }
    out.chosen = audio_output_;
    out.current = audio_output_.empty() ? audio_device_
                  : audio_output_ == kAudioOutputSystem ? "Built-in Audio Pro"
                                                        : audio_output_;
    post_event(to_event(out));
    return present;
}

}  // namespace sonora::api::testing
