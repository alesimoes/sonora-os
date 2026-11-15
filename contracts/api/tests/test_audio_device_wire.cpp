// SPDX-License-Identifier: GPL-3.0-or-later
//
// The audio device on the wire (ADR-0248, protocol 78): the two commands,
// the AudioDevices event's text round-tripping through the codec, and what
// this version cannot show refused by the decoder rather than half shown.
#include <cstdio>
#include <string>

#include "sonora/api/audio_device.h"
#include "sonora/api/wire.h"
#include "sonora/command.h"

using namespace sonora::api;

namespace {

int failures = 0;

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++failures;                                                          \
        }                                                                        \
    } while (0)

bool mentions(const std::string& text, const char* what) { return text.find(what) != std::string::npos; }

AudioDeviceReport two_devices() {
    AudioDeviceReport r;
    r.state = AudioDeviceState::Running;
    r.current = "UMC1820 Pro";
    r.sample_rate = 48000;
    r.buffer_frames = 128;
    r.devices = {{"UMC1820 Pro", 18, 20, true}, {"Built-in Audio Pro", 2, 2, false}};
    return r;
}

// Through the event and the wire, as an interface receives it.
bool through_wire(const AudioDeviceReport& r, AudioDeviceReport& back, std::string& why) {
    std::string bytes;
    wire::encode(to_event(r), bytes);
    EngineEvent e;
    if (!wire::decode(bytes, e, why)) return false;
    return from_event(e, back, why);
}

void commands() {
    CHECK(kProtocolVersion == 78);
    const sonora::CommandSpec* list = sonora::find_command(kCommandListAudioDevices);
    CHECK(list != nullptr && !list->takes_argument && sonora::is_engine_command(list->id));
    const sonora::CommandSpec* select = sonora::find_command(kCommandSelectAudioDevice);
    CHECK(select != nullptr && select->takes_argument && sonora::is_engine_command(select->id));
    std::string bytes, error;
    wire::encode(select_audio_device_request("hw:CARD=UMC1820,DEV=0"), bytes);
    CommandRequest back;
    CHECK(wire::decode(bytes, back, error));
    CHECK(back.command == kCommandSelectAudioDevice && back.argument == "hw:CARD=UMC1820,DEV=0");
    CHECK(back.target < 0);
    CHECK(list_audio_devices_request().command == kCommandListAudioDevices);
}

void report_round_trip() {
    const AudioDeviceReport r = two_devices();
    AudioDeviceReport back;
    std::string why;
    CHECK(through_wire(r, back, why));
    CHECK(back == r);

    // No device: why, and the refusal of the select that left it so.
    AudioDeviceReport none;
    none.sample_rate = 48000;
    none.reason = "no audio device is connected";
    none.refused = "\"UMC1820 Pro\" would not open: busy";
    CHECK(through_wire(none, back, why));
    CHECK(back == none && back.devices.empty());
}

void fields_cannot_split() {
    AudioDeviceReport r = two_devices();
    r.devices[1].id = "Odd\tname\nhere";
    r.refused = "line one\nline two";
    AudioDeviceReport back;
    std::string why;
    CHECK(through_wire(r, back, why));
    CHECK(back.devices.size() == 2 && back.devices[1].id == "Odd name here");
    CHECK(back.refused == "line one line two");
}

void refused_by_the_decoder() {
    const auto refused = [](const std::string& text, uint32_t flags, const char* what) {
        EngineEvent e;
        e.kind = EventKind::AudioDevices;
        e.flags = flags;
        e.text = text;
        std::string bytes, why;
        wire::encode(e, bytes);
        EngineEvent back;
        const bool no = !wire::decode(bytes, back, why);
        if (!no || !mentions(why, what)) std::fprintf(stderr, "  said: %s\n", why.c_str());
        return no && mentions(why, what);
    };
    CHECK(refused("1\tA\t48000\t128\t", 1, "fields"));
    CHECK(refused("2\tA\t48000\t128\t\t", 2, "does not define"));
    CHECK(refused("1\t\t48000\t128\t\t", 1, "no device"));
    CHECK(refused("0\t\t48000\t0\t\t", 0, "no reason"));
    CHECK(refused("1\tA\tfast\t128\t\t", 1, "not a number"));
    CHECK(refused("1\tA\t48000\t128\t\t\nA\t18\t20", 1, "line 1"));
    CHECK(refused("1\tA\t48000\t128\t\t\nA\t18\t20\tyes", 1, "line 1"));
    CHECK(refused("1\tA\t48000\t128\t\t", 0, "flags"));
    std::string many = "1\tA\t48000\t128\t\t";
    for (std::size_t i = 0; i <= kMaxAudioDevices; ++i) many += "\nA\t2\t2\t0";
    CHECK(refused(many, 1, "cap"));
}

void encode_cuts_at_the_cap() {
    AudioDeviceReport r = two_devices();
    r.devices.assign(kMaxAudioDevices + 5, AudioDeviceInfo{"dev", 2, 2, false});
    AudioDeviceReport back;
    std::string why;
    CHECK(decode_audio_devices(encode_audio_devices(r), back, why));
    CHECK(back.devices.size() == kMaxAudioDevices);
}

void other_kinds_are_not_reports() {
    EngineEvent e;
    e.kind = EventKind::Notice;
    e.text = encode_audio_devices(two_devices());
    AudioDeviceReport back;
    std::string why;
    CHECK(!from_event(e, back, why) && mentions(why, "not an audio device"));
}

}  // namespace

int main() {
    commands();
    report_round_trip();
    fields_cannot_split();
    refused_by_the_decoder();
    encode_cuts_at_the_cap();
    other_kinds_are_not_reports();
    if (failures != 0) {
        std::fprintf(stderr, "%d failure(s)\n", failures);
        return 1;
    }
    std::printf("api_audio_device: all passed\n");
    return 0;
}
