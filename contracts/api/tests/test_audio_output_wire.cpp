// SPDX-License-Identifier: GPL-3.0-or-later
//
// The output device on the wire (ADR-0248, amendment of 2026-12-27): the
// command, the AudioOutput event's text through the codec, what the decoder
// refuses.
#include <cstdio>
#include <string>

#include "sonora/api/audio_output.h"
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

void the_command_is_the_engines() {
    const sonora::CommandSpec* select = sonora::find_command(kCommandSelectAudioOutput);
    CHECK(select != nullptr && select->takes_argument && sonora::is_engine_command(select->id));
    std::string bytes, error;
    wire::encode(select_audio_output_request("Headphones"), bytes);
    CommandRequest back;
    CHECK(wire::decode(bytes, back, error));
    CHECK(back.command == kCommandSelectAudioOutput && back.argument == "Headphones");
}

void the_report_round_trips() {
    for (const AudioOutputReport& r :
         {AudioOutputReport{}, AudioOutputReport{"Headphones", "Built-in Audio Pro", ""},
          AudioOutputReport{"", "UMC1820 Pro", "\"X\" is not connected"}}) {
        std::string bytes, why;
        wire::encode(to_event(r), bytes);
        EngineEvent e;
        AudioOutputReport back;
        CHECK(wire::decode(bytes, e, why));
        CHECK(from_event(e, back, why) && back == r);
    }
    AudioOutputReport back;
    std::string why;
    CHECK(decode_audio_output(encode_audio_output({"a\tb\nc", "", ""}), back, why));
    CHECK(back.chosen == "a b c");
}

void the_decoder_refuses_other_shapes() {
    const auto refused = [](const std::string& text, uint32_t flags) {
        EngineEvent e;
        e.kind = EventKind::AudioOutput;
        e.flags = flags;
        e.text = text;
        std::string bytes, why;
        wire::encode(e, bytes);
        EngineEvent back;
        return !wire::decode(bytes, back, why) && !why.empty();
    };
    CHECK(refused("", 0));
    CHECK(refused("a\tb", 0));
    CHECK(refused("a\tb\tc\td", 0));
    CHECK(refused("a\tb\tc\n", 0));
    CHECK(refused("a\tb\tc", 1));
    EngineEvent other;
    other.kind = EventKind::Notice;
    other.text = "a\tb\tc";
    AudioOutputReport out;
    std::string why;
    CHECK(!from_event(other, out, why) && !why.empty());
}

}  // namespace

int main() {
    the_command_is_the_engines();
    the_report_round_trips();
    the_decoder_refuses_other_shapes();
    if (failures != 0) {
        std::fprintf(stderr, "%d failure(s)\n", failures);
        return 1;
    }
    std::printf("api_audio_output: all passed\n");
    return 0;
}
