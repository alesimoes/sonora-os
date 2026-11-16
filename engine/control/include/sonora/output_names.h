// SPDX-License-Identifier: GPL-3.0-or-later
//
// The device's name for each engine output (Hello::output_names and the
// AudioDevices report, ADR-0265): out_k plays on the device's k-th playback
// port in channel order, so its name is that port's, without the client
// prefix ("playback_AUX7"). An output the device has no port for is named
// "", which the UI shows as "Out N".
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "sonora/audio_backend.h"

namespace sonora {

// `count` names from the playback ports of `device`; when it has none (or is
// empty), the only playback device's, or all empty when there are several.
std::vector<std::string> output_names_of(const std::vector<backend::PortInfo>& playback,
                                         const std::string& device, uint32_t count);

}  // namespace sonora
