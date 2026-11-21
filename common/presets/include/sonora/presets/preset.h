// SPDX-License-Identifier: GPL-3.0-or-later
//
// A preset of the AI tone/mix family (ADR-0330): what one of the five
// searches (ADR-0309/0312/0313/0315/0318) would propose, frozen as a small
// versioned document, `sonora.preset/1`. It names only native plugins and,
// optionally, a neural asset by sha256 (ADR-0323); it never names a file
// path, an artist, a band or a product (ADR-0004/0011).
//
// Plain data. Parsing, writing and the content hash live in preset_codec.h;
// the policy checks in preset_validate.h; the two library tiers in
// preset_library.h. Nothing here is for the audio thread.
#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace sonora::presets {

// The format tag this build reads and writes. A higher `/N` is refused as
// "newer version", never read in part.
inline constexpr const char* kFormat = "sonora.preset/1";
inline constexpr const char* kFormatPrefix = "sonora.preset/";

enum class Family { Guitar, Drums, VocalSeat, VocalHarmony, Mix, Master };

enum class GainClass { Clean, Edge, Crunch, HighGain };

// Measurable style descriptors: a closed tag vocabulary (preset_vocab.h)
// plus numbers the analyzers report. Every number is optional because each
// family measures a different subset (gain_class means nothing to a master).
struct Style {
    std::vector<std::string> tags;  // written sorted
    std::optional<float> tilt_db_oct;
    std::optional<float> low_db;
    std::optional<float> mid_db;
    std::optional<float> high_db;
    std::optional<float> crest_db;
    std::optional<float> lufs;
    std::optional<GainClass> gain_class;
};

// One native plugin in the visible chain. Parameters missing from `params`
// keep the plugin's default.
struct ChainSlot {
    std::string plugin_id;
    int slot = 0;
    std::map<std::string, float> params;
};

enum class NeuralRole { Amp, Cabinet, AmpCabinet };

// A neural model asset by content (ADR-0323): the preset is still usable
// without it (native chain only, with a warning, never a substitute).
struct NeuralAsset {
    std::string sha256;
    NeuralRole role = NeuralRole::Amp;
    std::optional<std::string> eco_sha256;
};

struct Metric {
    float value = 0.0f;
    float tolerance = 0.0f;
};

struct CurvePoint {
    float hz = 0.0f;
    float db = 0.0f;
};

// The family's target block in one neutral shape: a response curve with its
// tolerance and named scalar metrics with theirs. F1 maps each family's
// typed report (ADR-0309 ...) onto it; the contract stays family-agnostic so
// a sixth search needs no format version.
struct Targets {
    std::vector<CurvePoint> curve;  // strictly ascending hz
    float curve_tolerance_db = 0.0f;
    std::map<std::string, Metric> metrics;
};

enum class Source { Factory, User, Agent };

struct Generator {
    std::string tool;     // e.g. "make-factory", "preset-agent"
    std::string version;
    std::int64_t seed = 0;
    std::string recipe;   // replayable steps over opaque handles, no paths
};

struct Provenance {
    Source source = Source::User;
    std::string created;  // "YYYY-MM-DDTHH:MM:SSZ", UTC
    Generator generator;
};

struct Licence {
    std::string spdx;
    std::string attribution;
    bool non_commercial = false;
};

struct Preset {
    Family family = Family::Guitar;
    std::string name;
    std::string notes;
    Style style;
    std::vector<ChainSlot> chain;  // written sorted by slot
    std::optional<NeuralAsset> neural;
    Targets targets;
    Provenance provenance;
    Licence licence;
};

// Wire names of the enums, and back. `*_from` returns false on an unknown
// word; callers report it, nothing defaults silently.
const char* to_string(Family f);
const char* to_string(GainClass g);
const char* to_string(NeuralRole r);
const char* to_string(Source s);
bool family_from(const std::string& s, Family& out);
bool gain_class_from(const std::string& s, GainClass& out);
bool neural_role_from(const std::string& s, NeuralRole& out);
bool source_from(const std::string& s, Source& out);

// Every family, in wire order: the library lists folders in this order.
const std::vector<Family>& all_families();

}  // namespace sonora::presets
