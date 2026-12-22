// SPDX-License-Identifier: GPL-3.0-or-later
//
// Learn as a tool step (plan finisher.role_rack, L1; ADR-0356 section 15):
// `sonora-analyze finisher-learn`. Role stems already rendered by
// mix.render_subset go in with a manifest, the role profiles' stored targets
// and the finisher's neutral resolve do the rest, and one JSON out names the
// six learn_* values per insert plus the `before` values the manifest gave,
// so a later write (SetInsertParams through sonora-cli) can be reverted.
// Nothing here talks to the engine or writes parameters.
//
// Manifest (closed objects; an unknown or missing key is refused):
//   {"schema": "sonora.finisher_learn_manifest", "version": 1,
//    "inserts": [{"insert_id": "i1", "role": "guitar_base",
//                 "engine": "modern", "variant": "track",
//                 "stem": "stems/guitar_base.wav",
//                 "before": {"learn_sub": 0, ... "learn_air": 0}}]}
// Output:
//   {"schema": "sonora.finisher_learn", "version": 1,
//    "inserts": {"i1": {"role", "at_target", "learn": {learn_*}, "before": {learn_*},
//                       "moves": [...], "taste": [...],
//                       "notes": [{"param", "reason"}]}}}
// `notes` is optional and append-only (version stays 1; a reader that ignores
// unknown keys keeps working): one entry per learn_* value whose boost was
// dropped because its band lies inside the role profile's own HPF/cut band,
// reason "band inside profile cut".
// Inserts keep the manifest's order. The whole run is refused on the first
// entry that is Classic, Master, role-less or unreadable: no partial answer.
// Deterministic: the same stems, manifest and profiles give the same bytes.
#pragma once

#include <array>
#include <string>
#include <vector>

#include "sonora/finisher/modern/role_profiles.h"

namespace sonora::analyze {

inline constexpr const char* kLearnManifestSchema = "sonora.finisher_learn_manifest";
inline constexpr const char* kLearnOutputSchema = "sonora.finisher_learn";
inline constexpr int kLearnToolVersion = 1;

inline constexpr std::array<const char*, 6> kLearnParamIds = {
    "learn_sub", "learn_bass", "learn_lowmid", "learn_mid", "learn_pres", "learn_air"};

struct LearnManifestEntry {
    std::string insert_id;
    std::string role;      // "guitar_base" or the profile id "role_guitar_base"
    std::string engine;    // must be "modern"
    std::string variant;   // must be "track"
    std::string stem;
    std::array<float, 6> before{};
};

// Strict. Names the entry and key that break a rule.
bool parse_learn_manifest(const std::string& text, std::vector<LearnManifestEntry>& out,
                          std::string& error);

// Interleaved audio of one stem; the caller reads files, the library never does.
struct StemAudio {
    std::vector<float> samples;
    int channels = 0;
    int sample_rate = 0;
};

class StemLoader {
public:
    virtual ~StemLoader() = default;
    virtual bool load(const std::string& path, StemAudio& out, std::string& error) = 0;
};

struct LearnToolOptions {
    bool has_section = false;
    double start_s = 0.0;
    double end_s = 0.0;
    // Every manifest `stem` is a relative path under this directory; an
    // absolute path or a `..` component is refused. Empty = the path as given
    // to the loader (tests with in-memory stems).
    std::string stems_root;
};

// `roles`: the seed entries (finisher::modern::parse_seed or seed_entries).
bool run_finisher_learn(const std::vector<LearnManifestEntry>& manifest,
                        const std::vector<finisher::modern::SeedProfile>& roles, StemLoader& stems,
                        const LearnToolOptions& options, std::string& json_out, std::string& error);

// Creates `path` and writes `text`; refuses (false) when the file exists. A
// failed write removes the partial file this call created.
bool write_new_file(const std::string& path, const std::string& text, std::string& error);

}  // namespace sonora::analyze
