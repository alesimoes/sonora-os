// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/drumkit/kit.h"

#include <algorithm>
#include <cmath>

#include "sonora/json/json.h"

namespace sonora::drumkit {

namespace {

// 24 dB over full scale: float audio may pass 0 dBFS, a damaged file passes
// it by far more.
constexpr float kMaxMagnitude = 16.0f;

bool check_text(const std::string& s, std::size_t max_bytes, const char* what, std::string& error) {
    const bool control = std::any_of(s.begin(), s.end(), [](char c) {
        return static_cast<unsigned char>(c) < 0x20 || c == 0x7F;
    });
    if (s.size() <= max_bytes && !control && json::valid_utf8(s)) return true;
    error = std::string("the kit's ") + what + " is too long or has characters that cannot be shown";
    return false;
}

bool in_range(float v, float lo, float hi) { return v >= lo && v <= hi; }

// Null when the sample is good, else the rest of "sample 3 ...".
const char* sample_problem(const Sample& s, std::uint32_t channels) {
    const std::size_t frames = s.frames(channels);
    if (drum_index(s.drum) >= kDrumCount) return "is not a drum of a kit";
    if (s.layer >= kMaxLayers || s.round_robin >= kMaxRoundRobins) return "has too many layers or takes";
    if (frames == 0 || s.audio.size() != frames * channels) return "has no audio, or half a frame of it";
    if (frames > kMaxSampleFrames) return "is longer than one second";
    if (!in_range(s.anchor_frame, 0.0f, kMaxLeadFrames)) return "has its attack too far from its start";
    if (!(s.anchor_frame < static_cast<float>(frames))) return "ends before its attack";
    if (!in_range(s.gain_db, -60.0f, 24.0f) || !in_range(s.level_db, -120.0f, 24.0f)) return "has a level out of range";
    if (s.hits_averaged < 1 || s.hits_averaged > 65535 || s.composite != (s.hits_averaged > 1)) {
        return "does not say how many hits it is made of";
    }
    for (float v : s.audio) {
        if (!in_range(v, -kMaxMagnitude, kMaxMagnitude)) return "has damaged audio";  // NaN too
    }
    return nullptr;
}

// Layers from 0 without a gap, and in each the round robins too: the player
// picks by count and must not find a hole.
bool check_places(const DrumKit& kit, std::string& error) {
    bool used[kDrumCount][kMaxLayers][kMaxRoundRobins] = {};
    for (std::size_t i = 0; i < kit.samples.size(); ++i) {
        const Sample& s = kit.samples[i];
        bool& place = used[drum_index(s.drum)][s.layer][s.round_robin];
        if (place) {
            error = "sample " + std::to_string(i + 1) + " takes the place of another one";
            return false;
        }
        place = true;
    }
    for (const auto& drum : used) {
        for (std::uint32_t l = 0; l < kMaxLayers; ++l) {
            for (std::uint32_t r = 0; r < kMaxRoundRobins; ++r) {
                if (!drum[l][r]) continue;
                if ((r > 0 && !drum[l][r - 1]) || (l > 0 && !drum[l - 1][0])) {
                    error = "the kit's layers or takes have a gap";
                    return false;
                }
            }
        }
    }
    return true;
}

}  // namespace

const char* drum_name(Drum d) {
    switch (d) {
        case Drum::Kick: return "kick";
        case Drum::Snare: return "snare";
        case Drum::HighTom: return "high tom";
        case Drum::MidTom: return "mid tom";
        case Drum::FloorTom: break;
    }
    return "floor tom";
}

bool drum_from_word(const std::string& word, Drum& out) {
    for (const Drum d : kAllDrums) {
        if (word != drum_word(d)) continue;
        out = d;
        return true;
    }
    return false;
}

const PieceInfo& KitInfo::piece(Drum drum) const {
    switch (drum) {
        case Drum::Kick: return kick;
        case Drum::Snare: return snare;
        case Drum::HighTom: return high_tom;
        case Drum::MidTom: return mid_tom;
        case Drum::FloorTom: break;
    }
    return floor_tom;
}

KitInfo kit_info(const DrumKit& kit) {
    KitInfo info;
    info.name = kit.name;
    info.source_note = kit.source_note;
    info.channels = kit.channels;
    for (const Sample& s : kit.samples) {
        PieceInfo& p = info.piece(s.drum);
        p.layers = std::max(p.layers, s.layer + 1);
        ++p.samples;
        p.composite = p.composite || s.composite;
    }
    return info;
}

bool check_kit(const DrumKit& kit, std::string& error) {
    if (kit.name.empty()) {
        error = "the kit has no name";
        return false;
    }
    if (!check_text(kit.name, kMaxNameBytes, "name", error)) return false;
    if (!check_text(kit.source_note, kMaxNoteBytes, "source note", error)) return false;
    if (kit.channels < 1 || kit.channels > kMaxChannels) {
        error = "the kit is neither mono nor stereo";
        return false;
    }
    if (kit.samples.empty()) {
        error = "the kit has no hits";
        return false;
    }
    if (kit.samples.size() > kMaxSamples) {
        error = "the kit has more than " + std::to_string(kMaxSamples) + " samples";
        return false;
    }
    for (std::size_t i = 0; i < kit.samples.size(); ++i) {
        const char* why = sample_problem(kit.samples[i], kit.channels);
        if (why != nullptr) {
            error = "sample " + std::to_string(i + 1) + " " + why;
            return false;
        }
    }
    return check_places(kit, error);
}

}  // namespace sonora::drumkit
