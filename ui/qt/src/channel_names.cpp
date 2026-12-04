// SPDX-License-Identifier: GPL-3.0-or-later
#include "channel_names.h"

#include <cstdint>

#include "sonora/device_channels.h"

namespace sonora::ui {

std::string default_io_name(IoSide side, std::size_t index, const std::string& device) {
    namespace dc = sonora::device;
    const auto dir = side == IoSide::Input ? dc::Direction::capture : dc::Direction::playback;
    std::string label = dc::channel_label(device, dir, static_cast<uint32_t>(index));
    if (!label.empty()) return label;
    return (side == IoSide::Input ? "In " : "Out ") + std::to_string(index + 1);
}

std::string default_pair_name(IoSide side, std::size_t first, const std::string& device) {
    const std::string a = default_io_name(side, first, device);
    const std::string b = default_io_name(side, first + 1, device);
    // Every label is "<group> <member>": two of one group read as a range.
    const std::size_t sa = a.rfind(' ');
    const std::size_t sb = b.rfind(' ');
    if (sa != std::string::npos && sa == sb && a.compare(0, sa, b, 0, sb) == 0) {
        return a + "-" + b.substr(sb + 1);
    }
    return a + " + " + b;
}

}  // namespace sonora::ui
