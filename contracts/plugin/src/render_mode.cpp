// SPDX-License-Identifier: GPL-3.0-or-later
//
// SetRenderMode's codec (ADR-0305). Two bytes, so it reads them directly
// rather than sharing host_control.cpp's Reader: same rules, a short buffer,
// a wrong type byte, a bool other than 0 or 1 and trailing bytes refused.
#include "sonora/plugin/render_mode.h"

#include <cstdint>

namespace sonora::plugin::control {

void encode(const SetRenderMode& m, std::string& out) {
    out.clear();
    out.push_back(static_cast<char>(Type::SetRenderMode));
    out.push_back(static_cast<char>(m.render ? 1 : 0));
}

bool decode(std::string_view b, SetRenderMode& m, std::string& error) {
    if (b.empty()) {
        error = "type: short buffer";
        return false;
    }
    const auto t = static_cast<uint8_t>(b[0]);
    if (t != static_cast<uint8_t>(Type::SetRenderMode)) {
        error = "type byte " + std::to_string(t) + ", not " +
                std::to_string(static_cast<unsigned>(Type::SetRenderMode));
        return false;
    }
    if (b.size() < 2) {
        error = "render: short buffer";
        return false;
    }
    const auto v = static_cast<uint8_t>(b[1]);
    if (v > 1) {
        error = "render is not a bool";
        return false;
    }
    if (b.size() != 2) {
        error = std::to_string(b.size() - 2) + " trailing byte(s)";
        return false;
    }
    m.render = v == 1;
    return true;
}

}  // namespace sonora::plugin::control
