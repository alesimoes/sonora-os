// SPDX-License-Identifier: GPL-3.0-or-later
//
// The `lossy_v1` grade policy (ADR-0350 §5): what a report may still claim
// once the reference went through a lossy codec. AAC/Opus quantisation and
// the codec's low-pass read as distortion, smear decays and transients, and
// joint stereo narrows the top: so time-based and dynamic rows stop at
// Approximate, saturation is Not reached, width stops at Matched, and any
// EQ term above the codec cut-off leaves the fit. A ceiling only lowers;
// Exact never exists in refx (ADR-0339). The thresholds are starting values,
// tuned by the synthetic suite; changing them is an ADR amendment.
// Offline, header-only, allocates.
#pragma once

#include <algorithm>
#include <string>

#include "sonora/analyze/refx_report.h"

namespace sonora::analyze {

// The codec's usual low-pass sits around 16 kHz; above it the reference
// holds no information, only the cut.
inline constexpr double kLossyCutoffHz = 16000.0;

inline constexpr const char* kLossyReasonPrefix = "lossy source: ";

// True when the report must be graded under lossy_v1: an online source, a
// lossy or unknown codec, or the policy already named.
inline bool refx_needs_lossy_policy(const RefxReport& r) {
    if (!r.source) return false;
    const RefxSource& s = *r.source;
    return s.kind == RefxSourceKind::OnlineLossy || s.codec_class != RefxCodecClass::Lossless ||
           s.grade_policy == RefxGradePolicy::LossyV1;
}

// The highest grade lossy_v1 lets a row of this kind keep.
inline RefxGrade refx_lossy_ceiling(RefxKind kind) {
    switch (kind) {
    case RefxKind::Reverb:
    case RefxKind::Delay:
    case RefxKind::Dynamics:
        return RefxGrade::Approximate;
    case RefxKind::Saturation:
        return RefxGrade::NotReached;
    case RefxKind::Width:
    case RefxKind::Modulation:
    case RefxKind::Eq:
    case RefxKind::Density:
        return RefxGrade::Matched;
    }
    return RefxGrade::NotReached;
}

namespace refx_lossy_detail {

inline bool ends_with(const std::string& s, const char* suffix) {
    const std::string t(suffix);
    return s.size() >= t.size() && s.compare(s.size() - t.size(), t.size(), t) == 0;
}

// An EQ parameter that names a frequency above the cut-off (its id ends in
// `_hz`): the codec erased that band, so the reference cannot say anything
// about it.
inline bool above_cutoff(const RefxParam& p) { return ends_with(p.id, "_hz") && p.value > kLossyCutoffHz; }

inline RefxGrade lower_to(RefxGrade g, RefxGrade ceiling) {
    return static_cast<int>(g) >= static_cast<int>(ceiling) ? g : ceiling;
}

inline void note(RefxEffect& e, const char* why) {
    const std::string add = std::string(kLossyReasonPrefix) + why;
    e.reason = e.reason.empty() ? add : e.reason + "; " + add;
}

inline const char* why_for(RefxKind kind) {
    switch (kind) {
    case RefxKind::Reverb:
    case RefxKind::Delay: return "the codec smears decays and echoes";
    case RefxKind::Dynamics: return "the codec smears transients";
    case RefxKind::Saturation: return "codec quantisation reads as distortion";
    case RefxKind::Width: return "joint stereo narrows the image";
    default: return "the codec bends this measurement";
    }
}

inline void apply_to_effect(RefxEffect& e) {
    if (e.kind == RefxKind::Eq) {
        const auto before = e.params.size();
        e.params.erase(std::remove_if(e.params.begin(), e.params.end(), above_cutoff), e.params.end());
        if (e.params.size() != before) note(e, "the band above 16 kHz is the codec's cut, left out of the fit");
    }
    const RefxGrade lowered = lower_to(e.grade, refx_lossy_ceiling(e.kind));
    if (lowered != e.grade) {
        e.grade = lowered;
        note(e, why_for(e.kind));
    }
}

inline void apply_to_chain(RefxReport& r) {
    for (RefxChainStep& step : r.chain)
        step.params.erase(std::remove_if(step.params.begin(), step.params.end(), above_cutoff), step.params.end());
}

}  // namespace refx_lossy_detail

// Applies lossy_v1 in place when the report needs it, and names the policy
// in `source` so the report stays consistent (refx_source_consistent).
// Returns whether it applied. Idempotent.
inline bool apply_refx_lossy_policy(RefxReport& r) {
    if (!refx_needs_lossy_policy(r)) return false;
    for (RefxStem& stem : r.stems)
        for (RefxEffect& e : stem.effects) refx_lossy_detail::apply_to_effect(e);
    refx_lossy_detail::apply_to_chain(r);
    r.source->grade_policy = RefxGradePolicy::LossyV1;
    return true;
}

}  // namespace sonora::analyze
