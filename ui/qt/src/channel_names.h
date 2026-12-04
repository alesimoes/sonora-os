// SPDX-License-Identifier: GPL-3.0-or-later
//
// The default name of a hardware input or output: what the I/O Setup, the
// input picker, a track's input button, the New Tracks dialog and the Out
// chooser show for a channel the operator has not renamed (io_names.h).
//
// On an interface we know it is the label printed on its panel, from the one
// table in common/base (sonora/device_channels.h): input 11 of a UMC1820 is
// "ADAT 1", not "In 11". Anything else, an unknown device or a channel past
// the table, keeps Pro Tools' default, "In N" / "Out N". `device` is the
// engine's AudioDevices `current` (backend::PortInfo::device), "" when no
// device runs or the engine has not said.
//
// No Qt here: a test can check it without a display.
#pragma once

#include <cstddef>
#include <string>

namespace sonora::ui {

enum class IoSide { Input, Output };

// Input or output `index` (from 0): "Mic/Line 1", "S/PDIF L", "ADAT 3" on a
// known device, else "In 1", "Out 2".
std::string default_io_name(IoSide side, std::size_t index, const std::string& device = {});

// The pair from `first` (from 0): one range when both are in one group
// ("ADAT 1-2", "S/PDIF L-R", "In 3-4"), the two joined by " + " when the
// pair crosses groups ("Mic/Line 8 + S/PDIF L").
std::string default_pair_name(IoSide side, std::size_t first, const std::string& device = {});

}  // namespace sonora::ui
