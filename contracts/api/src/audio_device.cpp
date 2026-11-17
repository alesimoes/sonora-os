// SPDX-License-Identifier: GPL-3.0-or-later
//
// The AudioDevices event's text (ADR-0248, protocol 78). Its own file so
// wire.cpp does not grow; wire.cpp only asks audio_device_event_problem().
#include "sonora/api/audio_device.h"

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace sonora::api {

namespace {

constexpr std::size_t kStateFields = 6;
constexpr std::size_t kDeviceFields = 4;
// The model's kMaxOutputChannels, which contracts/api may not include.
constexpr std::size_t kMaxDeviceOutputs = 64;

void put_field(std::string& out, const std::string& field) {
    for (const char c : field) {
        const auto u = static_cast<unsigned char>(c);
        out.push_back(u < 0x20 || u == 0x7F ? ' ' : c);
    }
}

std::vector<std::string> split(const std::string& line, char sep) {
    std::vector<std::string> parts;
    std::size_t start = 0;
    for (;;) {
        const std::size_t end = line.find(sep, start);
        if (end == std::string::npos) {
            parts.push_back(line.substr(start));
            return parts;
        }
        parts.push_back(line.substr(start, end - start));
        start = end + 1;
    }
}

bool parse_u32(const std::string& s, uint32_t& out) {
    if (s.empty() || s.size() > 10) return false;
    uint64_t v = 0;
    for (const char c : s) {
        if (c < '0' || c > '9') return false;
        v = v * 10 + static_cast<uint64_t>(c - '0');
    }
    if (v > UINT32_MAX) return false;
    out = static_cast<uint32_t>(v);
    return true;
}

}  // namespace

std::string encode_audio_devices(const AudioDeviceReport& r) {
    std::string out;
    out += std::to_string(static_cast<uint32_t>(r.state));
    out.push_back('\t');
    put_field(out, r.current);
    out.push_back('\t');
    out += std::to_string(r.sample_rate);
    out.push_back('\t');
    out += std::to_string(r.buffer_frames);
    out.push_back('\t');
    put_field(out, r.reason);
    out.push_back('\t');
    put_field(out, r.refused);
    for (const std::string& name : r.output_names) {
        out.push_back('\t');
        put_field(out, name);
    }
    std::size_t n = 0;
    for (const AudioDeviceInfo& d : r.devices) {
        if (n++ == kMaxAudioDevices) break;
        out.push_back('\n');
        put_field(out, d.id);
        out.push_back('\t');
        out += std::to_string(d.capture_channels);
        out.push_back('\t');
        out += std::to_string(d.playback_channels);
        out.push_back('\t');
        out.push_back(d.usb ? '1' : '0');
    }
    return out;
}

bool decode_audio_devices(const std::string& text, AudioDeviceReport& out, std::string& why) {
    const std::vector<std::string> lines = split(text, '\n');
    const std::vector<std::string> head = split(lines.front(), '\t');
    if (head.size() < kStateFields || head.size() > kStateFields + kMaxDeviceOutputs) {
        why = "an audio device report whose first line has " + std::to_string(head.size()) +
              " fields, not " + std::to_string(kStateFields) + " and up to " +
              std::to_string(kMaxDeviceOutputs) + " output names";
        return false;
    }
    AudioDeviceReport r;
    uint32_t state = 0;
    if (!parse_u32(head[0], state) || state > kLastAudioDeviceState) {
        why = "an audio device report in state \"" + head[0] + "\", which this version does not define";
        return false;
    }
    r.state = static_cast<AudioDeviceState>(state);
    r.current = head[1];
    if (!parse_u32(head[2], r.sample_rate) || !parse_u32(head[3], r.buffer_frames)) {
        why = "an audio device report whose rate or period is not a number";
        return false;
    }
    r.reason = head[4];
    r.refused = head[5];
    r.output_names.assign(head.begin() + kStateFields, head.end());
    if (r.state == AudioDeviceState::Running && r.current.empty()) {
        why = "an audio device report running on no device";
        return false;
    }
    if (r.state == AudioDeviceState::None && r.reason.empty()) {
        why = "an audio device report with no device and no reason";
        return false;
    }
    if (lines.size() - 1 > kMaxAudioDevices) {
        why = "an audio device report of " + std::to_string(lines.size() - 1) +
              " devices, over the cap of " + std::to_string(kMaxAudioDevices);
        return false;
    }
    for (std::size_t i = 1; i < lines.size(); ++i) {
        const std::vector<std::string> f = split(lines[i], '\t');
        AudioDeviceInfo d;
        if (f.size() != kDeviceFields || f[0].empty() || !parse_u32(f[1], d.capture_channels) ||
            !parse_u32(f[2], d.playback_channels) || (f[3] != "0" && f[3] != "1")) {
            why = "audio device line " + std::to_string(i) + " is not \"id, inputs, outputs, usb\"";
            return false;
        }
        d.id = f[0];
        d.usb = f[3] == "1";
        r.devices.push_back(std::move(d));
    }
    out = std::move(r);
    why.clear();
    return true;
}

EngineEvent to_event(const AudioDeviceReport& report) {
    EngineEvent e;
    e.kind = EventKind::AudioDevices;
    e.flags = static_cast<uint32_t>(report.state);
    e.text = encode_audio_devices(report);
    return e;
}

std::string audio_device_event_problem(const EngineEvent& e) {
    AudioDeviceReport r;
    std::string why;
    if (!decode_audio_devices(e.text, r, why)) return why;
    if (e.flags != static_cast<uint32_t>(r.state)) {
        return "an audio device event whose flags " + std::to_string(e.flags) +
               " are not its report's state";
    }
    return {};
}

bool from_event(const EngineEvent& e, AudioDeviceReport& out, std::string& why) {
    if (e.kind != EventKind::AudioDevices) {
        why = "not an audio device event";
        return false;
    }
    AudioDeviceReport r;
    if (!decode_audio_devices(e.text, r, why)) return false;
    if (e.flags != static_cast<uint32_t>(r.state)) {
        why = "an audio device event whose flags are not its report's state";
        return false;
    }
    out = std::move(r);
    return true;
}

}  // namespace sonora::api
