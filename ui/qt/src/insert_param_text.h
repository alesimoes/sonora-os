// SPDX-License-Identifier: GPL-3.0-or-later
//
// A value typed into a parameter's readout, read the way the readout writes
// it (param_text): a label or On/Off for a stepped value, "50 %" or a bare
// percentage for a normalised VST3 value, a number with the parameter's own
// unit for a LV2 one ("1.5 kHz" on a Hz parameter). The parameter's range is
// the only authority: a value outside it is refused with the range in the
// words, never clamped, because a knob that quietly lands elsewhere than
// the engineer typed is a control that lies.
#pragma once

#include <string>

#include "sonora/api/messages.h"

namespace sonora::ui {

struct ParamTextResult {
    bool ok = false;
    float value = 0.0f;   // format-native, what PluginParameterChange carries
    std::string why;      // when !ok, in words the operator reads
};

// A parameter's number as the readout prints it, without the unit: as many
// decimals as `unit` is read in, and a zero never drags a row of them.
std::string param_number(float value, const std::string& unit);

ParamTextResult parse_param_text(const api::PluginInfo& plugin, const api::PluginParam& p,
                                 const std::string& text);

}  // namespace sonora::ui
