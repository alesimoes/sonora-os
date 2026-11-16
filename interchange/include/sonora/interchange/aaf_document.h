// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// Neutral AAF document (ADR-0154): what the importer needs from an AAF file,
// as plain structs. The only code that sees libaaf types is an AafReader
// implementation; everything else maps from this.

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <variant>
#include <vector>

namespace sonora::interchange {

// Exact rational: video-rate edit rates (25/1, 30000/1001) must not go
// through a double.
struct AafRational {
    std::int64_t num = 0, den = 1;
};

// The interpolation an AAF names for a fade or an envelope. Unspecified is
// what a file that names none gets: the AAF edit protocol's default, linear.
enum class AafCurve { Unspecified, Linear, Power, BSpline, Log, Constant };

struct AafFade {
    std::int64_t length = 0;  // edit units of the slot
    AafCurve curve = AafCurve::Unspecified;
};

// A varying value: `t` is 0..1 along the thing it belongs to (a clip, or the
// whole track for a fader or pan), `value` is a linear multiplier for a gain
// and 0..1 (0 left, 1 right) for a pan.
struct AafPoint {
    double t = 0.0, value = 0.0;
};
struct AafEnvelope {
    std::vector<AafPoint> points;
    AafCurve curve = AafCurve::Unspecified;
};

// One channel a clip plays: a source mob and which of its channels (0 based).
struct AafChannelSource {
    std::string mob_id;
    std::uint16_t channel = 0;
};

struct AafSourceClip {
    std::string mob_id;  // the source mob's MobID (UMID), empty if none
    std::int64_t start = 0, length = 0;  // edit units
    std::optional<double> gain_db;
    std::optional<AafEnvelope> gain_envelope;  // clip gain that varies
    bool mute = false;
    std::optional<AafFade> fade_in, fade_out;
    // One entry per channel the clip plays, in order; empty means the mob's
    // own channels in order (a mono or interleaved-stereo file).
    std::vector<AafChannelSource> channel_sources;
};
struct AafFiller {
    std::int64_t length = 0;
};
struct AafTransition {
    std::int64_t length = 0, cut_point = 0;
    AafCurve curve = AafCurve::Unspecified;
};
using AafComponent = std::variant<AafSourceClip, AafFiller, AafTransition>;

struct AafTimecode {
    std::int64_t start = 0;  // frames
    int fps = 0;
    bool drop = false;
};
struct AafMarker {
    std::int64_t position = 0;  // edit units
    std::string name;
};

struct AafSlot {
    std::string name;
    AafRational edit_rate{48000, 1};
    std::vector<AafComponent> clips;  // one Sequence, in order
    std::vector<AafMarker> markers;
    // The strip of the track, as the exporting DAW wrote it.
    int channels = 0;  // 0 unknown, 1 mono, 2 stereo
    std::optional<double> gain_db;              // constant fader
    std::optional<AafEnvelope> gain_envelope;   // fader automation
    std::optional<double> pan;                  // 0 left, 0.5 centre, 1 right
    std::optional<AafEnvelope> pan_envelope;
    bool mute = false, solo = false;
};

struct AafMob {
    std::string mob_id, name;
    bool is_source = false;  // source mob (media) versus composition mob
    std::string media_path;  // essence file for a source mob, if external
    int channels = 0;        // channels of the essence file, 0 unknown
    std::vector<AafSlot> slots;
};

struct AafDocument {
    std::vector<AafMob> mobs;
    std::optional<AafTimecode> timecode;
    // Content the reader saw and cannot express here (automation, effects
    // other than gain, video); the importer forwards it to the report.
    std::vector<std::string> unmapped;
};

// Whether the media file a source path names can be found; the importer
// leaves out what it cannot (the owner of the probe knows where to look).
using AafMediaProbe = std::function<bool(const std::string& path)>;

class AafReader {
public:
    virtual ~AafReader() = default;
    virtual bool read(const std::string& path, AafDocument& out, std::string& error) = 0;
};

}  // namespace sonora::interchange
