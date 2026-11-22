// SPDX-License-Identifier: GPL-3.0-or-later
//
// Where a `sonora.refx/1` reference came from (ADR-0350 §5, additive
// amendment to ADR-0339): the optional `source` object of the report. It
// names the kind of source, the codec class measured on the file and the
// grade policy applied, and never a URL or a path: the report leaves the
// machine through the privacy gate, the link stays in the owner's library.
// Absent = a local file, graded as before. Offline only.
#pragma once

#include <cstddef>
#include <string>

namespace sonora::analyze {

enum class RefxSourceKind { Local, OnlineLossy };
// From the decoded file's codec, never from its extension; Unknown is
// graded as Lossy.
enum class RefxCodecClass { Lossless, Lossy, Unknown };
// None: the grades as ADR-0339 gives them. LossyV1: the ceilings of
// ADR-0350 §5 (reverb, dynamics and delay at most Approximate, saturation
// Not reached, the band above the codec cut-off left out of the fit).
enum class RefxGradePolicy { None, LossyV1 };

struct RefxSource {
    RefxSourceKind kind = RefxSourceKind::Local;
    RefxCodecClass codec_class = RefxCodecClass::Lossless;
    RefxGradePolicy grade_policy = RefxGradePolicy::None;
};

namespace refx_source_detail {

// Its own lookup, so `refx_report.h` can include this header.
template <typename E, std::size_t N>
inline bool from_name(const std::string& s, const char* const (&names)[N], E& out) {
    for (std::size_t i = 0; i < N; ++i)
        if (s == names[i]) {
            out = static_cast<E>(i);
            return true;
        }
    return false;
}

inline constexpr const char* kSourceKindNames[] = {"local", "online_lossy"};
inline constexpr const char* kCodecClassNames[] = {"lossless", "lossy", "unknown"};
inline constexpr const char* kGradePolicyNames[] = {"none", "lossy_v1"};

}  // namespace refx_source_detail

inline const char* refx_source_kind_name(RefxSourceKind k) {
    return refx_source_detail::kSourceKindNames[static_cast<int>(k)];
}
inline const char* refx_codec_class_name(RefxCodecClass c) {
    return refx_source_detail::kCodecClassNames[static_cast<int>(c)];
}
inline const char* refx_grade_policy_name(RefxGradePolicy p) {
    return refx_source_detail::kGradePolicyNames[static_cast<int>(p)];
}
inline bool parse_refx_source_kind(const std::string& s, RefxSourceKind& out) {
    return refx_source_detail::from_name(s, refx_source_detail::kSourceKindNames, out);
}
inline bool parse_refx_codec_class(const std::string& s, RefxCodecClass& out) {
    return refx_source_detail::from_name(s, refx_source_detail::kCodecClassNames, out);
}
inline bool parse_refx_grade_policy(const std::string& s, RefxGradePolicy& out) {
    return refx_source_detail::from_name(s, refx_source_detail::kGradePolicyNames, out);
}

// An online source, or a file whose codec is lossy or unknown, is never
// graded without the lossy ceilings: a report cannot claim lossless-grade
// confidence for audio the codec has already bent.
inline bool refx_source_consistent(const RefxSource& s) {
    const bool lossy = s.kind == RefxSourceKind::OnlineLossy || s.codec_class != RefxCodecClass::Lossless;
    return !lossy || s.grade_policy == RefxGradePolicy::LossyV1;
}

}  // namespace sonora::analyze
