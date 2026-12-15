// SPDX-License-Identifier: GPL-3.0-or-later
//
// Guitar Rebuild's offline spectral-match render reference (ADR-0379 §6):
// its checks and its JSON form.
#include <utility>

#include "guitar_rebuild_render_wire.h"

namespace sonora::api {

namespace {

constexpr const char* kPhases[] = {"minimum", "linear"};
constexpr const char kAudioDir[] = "Audio Files/";

bool refuse(std::string& why, const std::string& what) {
    why = what;
    return false;
}

bool ends_with(const std::string& s, const char* tail) {
    const std::string t(tail);
    return s.size() > t.size() && s.compare(s.size() - t.size(), t.size(), t) == 0;
}

// Relative, under Audio Files/, no "..", no control byte, no backslash.
bool session_audio_path(const std::string& s, const char* tail) {
    if (s.size() > kMaxRebuildText || s.rfind(kAudioDir, 0) != 0 || !ends_with(s, tail))
        return false;
    if (s.find("..") != std::string::npos || s.find('\\') != std::string::npos) return false;
    for (const char c : s)
        if (static_cast<unsigned char>(c) < 0x20 || c == 0x7f) return false;
    return s.size() > sizeof kAudioDir - 1 + std::string(tail).size();
}

bool power_of_two(unsigned n) { return n && !(n & (n - 1)); }

void field(std::string& o, const char* k, const std::string& v) {
    json_lite::write_string(o, k);
    o += ':';
    json_lite::write_string(o, v);
}

}  // namespace

const char* spectral_phase_name(SpectralPhase p) { return kPhases[static_cast<unsigned>(p)]; }

bool validate_rebuild_render(const RebuildRender& r, std::string& why) {
    if (!r.rendered()) {
        if (!r.track_name.empty() || !r.gains_file.empty() || !r.sidecar.empty())
            return refuse(why, "render names files without an audio_file");
        return true;
    }
    bool name_ok = !r.track_name.empty() && r.track_name.size() <= kMaxRebuildText;
    for (const char c : r.track_name)
        name_ok = name_ok && static_cast<unsigned char>(c) >= 0x20 && c != 0x7f;
    if (!name_ok) return refuse(why, "render track_name is empty, too long or has a control byte");
    if (!session_audio_path(r.audio_file, ".wav") ||
        !session_audio_path(r.gains_file, ".spectral.f32") ||
        !session_audio_path(r.sidecar, ".spectral.json"))
        return refuse(why, "render paths must be under Audio Files/ with their suffix");
    if (!power_of_two(r.fft_size) || r.fft_size < kMinSpectralMatchFft ||
        r.fft_size > kMaxSpectralMatchFft)
        return refuse(why, "render fft_size is not a power of two in 65536..1048576");
    return true;
}

void write_rebuild_render(std::string& o, const RebuildRender& r) {
    o += '{';
    field(o, "track_name", r.track_name);
    o += ',';
    field(o, "audio_file", r.audio_file);
    o += ',';
    field(o, "gains_file", r.gains_file);
    o += ',';
    field(o, "sidecar", r.sidecar);
    o += ",\"fft_size\":";
    json_lite::write_number(o, r.fft_size);
    o += ',';
    field(o, "phase", spectral_phase_name(r.phase));
    o += '}';
}

bool read_rebuild_render(const json_lite::Value& v, RebuildRender& out, std::string& why) {
    using json_lite::Value;
    if (v.type != Value::Type::Object) return refuse(why, "render is not an object");
    RebuildRender r;
    int seen = 0;
    for (const auto& m : v.members) {
        const Value& x = m.second;
        std::string* text = m.first == "track_name"   ? &r.track_name
                            : m.first == "audio_file" ? &r.audio_file
                            : m.first == "gains_file" ? &r.gains_file
                            : m.first == "sidecar"    ? &r.sidecar
                                                      : nullptr;
        if (text) {
            if (x.type != Value::Type::String) return refuse(why, "render." + m.first + " has the wrong type");
            *text = x.text;
        } else if (m.first == "fft_size") {
            if (x.type != Value::Type::Number || !(x.number >= 0 && x.number <= kMaxSpectralMatchFft) ||
                x.number != static_cast<unsigned>(x.number))
                return refuse(why, "render.fft_size is not a size");
            r.fft_size = static_cast<unsigned>(x.number);
        } else if (m.first == "phase") {
            if (x.type != Value::Type::String) return refuse(why, "render.phase has the wrong type");
            if (x.text == kPhases[0]) r.phase = SpectralPhase::Minimum;
            else if (x.text == kPhases[1]) r.phase = SpectralPhase::Linear;
            else return refuse(why, "render.phase is not minimum or linear");
        } else {
            return refuse(why, "render." + m.first + " is an unknown key");
        }
        ++seen;
    }
    if (seen != 6) return refuse(why, "render is missing a key");
    out = std::move(r);
    return true;
}

}  // namespace sonora::api
