// SPDX-License-Identifier: GPL-3.0-or-later
//
// sonora-dsp-measure --spice-generate DIR --spice-kind heads --ngspice PATH
// [--work DIR]: every head's netlists and DIR/<head>/reference.json. A
// deliberate commit, like a golden file (ADR-0011 section 3.4). Never in CI.
#pragma once

#include <string>

namespace sonora::native::suites::amp_heads {

int spice_generate_heads(const std::string& dir, const std::string& ngspice, const std::string& work);

}  // namespace sonora::native::suites::amp_heads
