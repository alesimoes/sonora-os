// SPDX-License-Identifier: GPL-3.0-or-later
//
// The fine report, beside the contract proposal (ADR-0379 amendment pending):
// what the contract's six EQ bands cannot hold. The resolution of the measure
// and the noise of its estimate, every bell, the rounds and renders of the
// closed loop, the AS EQ limits, and the curves a plain spectrum view needs
// (reference, guitar, target, rendered, residual per 1/96-octave band).
// Settings and numbers, never audio. Offline only; allocates.
#pragma once

#include <string>

#include "gr_solver.h"

namespace sonora::analyze::guitar_rebuild {

inline constexpr const char* kFineSchema = "sonora.guitar_rebuild_fine/1";
// plugins/native/eq: bell Q 0.1-18, so a bell is at narrowest 2 asinh(1/36) /
// ln 2 = 0.080 octave wide; four bells an insert.
constexpr double kPluginMaxQ = 18.0;
constexpr double kPluginMinBellOctaves = 0.080;

std::string fine_report_to_json(const FineReport& f, const CriteriaResult& criteria);

}  // namespace sonora::analyze::guitar_rebuild
