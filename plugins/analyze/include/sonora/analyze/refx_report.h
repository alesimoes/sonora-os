// SPDX-License-Identifier: GPL-3.0-or-later
//
// The reference FX report `sonora.refx/1` (ADR-0339): what `sonora-analyze
// reference-fx` measured in one reference mix, stem by stem, and the
// settings of OUR processors that come closest. Numbers only: the reference
// is named by its sha256, never by a file name or path, and no field carries
// audio (ADR-0339 §privacy). JSON in `refx_report_json.h`, schema in
// `docs/schemas/refx-1.schema.json`. Offline only; allocates.
#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

#include "sonora/analyze/refx_source.h"

namespace sonora::analyze {

inline constexpr const char* kRefxFormat = "sonora.refx/1";

enum class RefxRole { Drums, Kick, Snare, Toms, Cymbals, Bass, Vocal, Guitar, Keys, Other };
enum class RefxKind { Reverb, Delay, Modulation, Width, Dynamics, Saturation, Eq, Density };
// ADR-0324's vocabulary. Exact is kept for the shared scale; a blind
// estimate from a mix never earns it (the contract refuses it on a stem).
enum class RefxGrade { Exact, Matched, Approximate, NotReached };
// dsp: a classical descriptor; net: the inverse estimator (ADR-0340);
// search: refined by analysis-by-synthesis through our chain.
enum class RefxMethod { Dsp, Net, Search };

namespace refx_detail {

template <typename E, std::size_t N>
inline bool from_name(const std::string& s, const char* const (&names)[N], E& out) {
    for (std::size_t i = 0; i < N; ++i)
        if (s == names[i]) {
            out = static_cast<E>(i);
            return true;
        }
    return false;
}

inline constexpr const char* kRoleNames[] = {"drums", "kick", "snare", "toms",  "cymbals",
                                             "bass",  "vocal", "guitar", "keys", "other"};
inline constexpr const char* kKindNames[] = {"reverb",   "delay",      "modulation", "width",
                                             "dynamics", "saturation", "eq",         "density"};
inline constexpr const char* kGradeNames[] = {"exact", "matched", "approximate", "not_reached"};
inline constexpr const char* kMethodNames[] = {"dsp", "net", "search"};

}  // namespace refx_detail

inline const char* refx_role_name(RefxRole r) { return refx_detail::kRoleNames[static_cast<int>(r)]; }
inline const char* refx_kind_name(RefxKind k) { return refx_detail::kKindNames[static_cast<int>(k)]; }
inline const char* refx_grade_name(RefxGrade g) { return refx_detail::kGradeNames[static_cast<int>(g)]; }
inline const char* refx_method_name(RefxMethod m) { return refx_detail::kMethodNames[static_cast<int>(m)]; }
inline bool parse_refx_role(const std::string& s, RefxRole& out) {
    return refx_detail::from_name(s, refx_detail::kRoleNames, out);
}
inline bool parse_refx_kind(const std::string& s, RefxKind& out) {
    return refx_detail::from_name(s, refx_detail::kKindNames, out);
}
inline bool parse_refx_grade(const std::string& s, RefxGrade& out) {
    return refx_detail::from_name(s, refx_detail::kGradeNames, out);
}
inline bool parse_refx_method(const std::string& s, RefxMethod& out) {
    return refx_detail::from_name(s, refx_detail::kMethodNames, out);
}

// One named number. Ids are the effect's descriptor names (`decay_s_1k`,
// `predelay_ms`, `wet_db`, `correlation`...) or, in a chain step, the
// plugin's stable parameter id.
struct RefxParam {
    std::string id;
    double value = 0.0;
};

struct RefxReference {
    std::string sha256;  // 64 lowercase hex digits; the only identity kept
    double duration_s = 0.0;
    double sample_rate = 0.0;
    double tempo_bpm = 0.0;  // 0 = unknown
};

struct RefxSeparatedStem {
    std::string name;       // the separator's stem name
    double leak_db = 0.0;   // estimated leakage of the other stems, <= 0
    double confidence = 0.0;  // 0..1
};

struct RefxSeparation {
    std::string model;  // manifest name, empty for the classical path
    bool non_commercial = false;
    std::vector<RefxSeparatedStem> stems;
};

struct RefxEffect {
    RefxKind kind = RefxKind::Reverb;
    std::vector<RefxParam> params;
    RefxGrade grade = RefxGrade::NotReached;
    std::string reason;  // why this grade, in the operator's words
    RefxMethod method = RefxMethod::Dsp;
};

struct RefxStem {
    RefxRole role = RefxRole::Other;
    std::vector<RefxEffect> effects;
};

struct RefxChainStep {
    RefxRole role = RefxRole::Other;  // the stem whose strip it goes on
    std::string plugin_id;            // our processor's stable id
    std::vector<RefxParam> params;
};

struct RefxSearchSummary {
    double distance = 0.0;  // the searcher's final weighted distance, >= 0; mean over stems
    int iterations = 0;
    double time_s = 0.0;
    long long seed = 0;     // same reference + seed -> same report (plan T6)
};

struct RefxReport {
    RefxReference reference;
    RefxSeparation separation;
    std::vector<RefxStem> stems;
    std::vector<RefxChainStep> chain;
    RefxSearchSummary search;
    std::vector<std::string> unreached;  // "not reachable with the native chain: missing X"
    std::optional<RefxSource> source;    // absent = a local file (ADR-0350 amendment)
};

}  // namespace sonora::analyze
