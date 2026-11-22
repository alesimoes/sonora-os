// SPDX-License-Identifier: GPL-3.0-or-later
//
// From a sonora.refx/1 report to the numbers mix.refx.register carries
// (ADR-0349 §5): the reverb step of the report's chain, in Sonora Reverb's
// units, turned into the engine's style units. Nothing is filled in and
// nothing is clamped: a missing or non-finite parameter refuses, and the
// engine refuses a value outside its ranges.
#pragma once

#include <string>

#include "sonora/api/refx_style.h"
#include "sonora/json/json.h"

namespace sonora::agent::ssp {

// The chain step used: the vocal's reverb, else the drums' (drums, snare,
// kick, toms, cymbals in that order), else the first reverb step. False,
// with `why`, when the report has no reverb step or one lacks decay,
// predelay, size, low_cut, high_cut, width or mix, or mix is 0 %.
bool refx_style_from_report(const json::Value& report, const std::string& tag,
                            api::RefStyleRegistration& out, std::string& why);

}  // namespace sonora::agent::ssp
