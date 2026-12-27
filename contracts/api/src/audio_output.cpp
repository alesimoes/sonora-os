// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/api/audio_output.h"

#include <algorithm>
#include <cstddef>
#include <utility>

namespace sonora::api {

namespace {

std::string field(std::string text) {
    for (char& c : text) {
        const auto u = static_cast<unsigned char>(c);
        if (u < 0x20 || u == 0x7F) c = ' ';
    }
    return text;
}

}  // namespace

std::string encode_audio_output(const AudioOutputReport& r) {
    return field(r.chosen) + '\t' + field(r.current) + '\t' + field(r.refused);
}

bool decode_audio_output(const std::string& text, AudioOutputReport& out, std::string& why) {
    if (std::count(text.begin(), text.end(), '\t') != 2 ||
        text.find('\n') != std::string::npos) {
        why = "an audio output report that is not \"chosen, in use, refused\"";
        return false;
    }
    const std::size_t first = text.find('\t');
    const std::size_t second = text.find('\t', first + 1);
    AudioOutputReport r;
    r.chosen = text.substr(0, first);
    r.current = text.substr(first + 1, second - first - 1);
    r.refused = text.substr(second + 1);
    out = std::move(r);
    why.clear();
    return true;
}

EngineEvent to_event(const AudioOutputReport& report) {
    EngineEvent e;
    e.kind = EventKind::AudioOutput;
    e.text = encode_audio_output(report);
    return e;
}

std::string audio_output_event_problem(const EngineEvent& e) {
    AudioOutputReport r;
    std::string why;
    if (!decode_audio_output(e.text, r, why)) return why;
    if (e.flags != 0) return "an audio output event with flags this version does not define";
    return {};
}

bool from_event(const EngineEvent& e, AudioOutputReport& out, std::string& why) {
    if (e.kind != EventKind::AudioOutput) {
        why = "not an audio output event";
        return false;
    }
    why = audio_output_event_problem(e);
    return why.empty() && decode_audio_output(e.text, out, why);
}

}  // namespace sonora::api
