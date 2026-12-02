// SPDX-License-Identifier: GPL-3.0-or-later
//
// The click strip's commands (ADR-0355, protocol 119): one parser for the
// engine and the fake engine, so both refuse the same arguments in the same
// words. Each edits a copy of settings.click that the caller applies as a
// SetSettings, outside edit undo like every fader (ADR-0022 §3).
//
//   click.set_level   "<dB>" from -144 to +6, or "-inf"
//   click.toggle_mute
//   click.set_output  "master", "<n>" (device outputs n and n+1, from 0) or
//                     "<n> mono" (output n alone): an Out chooser entry.
#pragma once

#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <string>

#include "sonora/model/click_bus.h"

namespace sonora::model {

inline constexpr const char* kClickSetLevel = "click.set_level";
inline constexpr const char* kClickToggleMute = "click.toggle_mute";
inline constexpr const char* kClickSetOutput = "click.set_output";

inline bool is_click_strip_command(const std::string& id) {
    return id == kClickSetLevel || id == kClickToggleMute || id == kClickSetOutput;
}

// `outputs`: the device outputs a route may name (model kMaxOutputChannels).
inline bool edit_click_strip(const std::string& id, const std::string& arg,
                             std::uint16_t outputs, ClickBus& c, std::string& why) {
    if (id == kClickToggleMute) {
        c.mute = !c.mute;
        return true;
    }
    if (id == kClickSetLevel) {
        if (arg == "-inf") {
            c.gain_db = kClickSilentDb;
            return true;
        }
        char* end = nullptr;
        const double db = arg.empty() ? NAN : std::strtod(arg.c_str(), &end);
        if (arg.empty() || end == nullptr || *end != '\0' || !std::isfinite(db) ||
            db < kClickSilentDb || db > kClickMaxGainDb) {
            why = "the click's level goes from -144 to +6 dB, or -inf; \"" + arg +
                  "\" is not one";
            return false;
        }
        c.gain_db = static_cast<float>(db);
        return true;
    }
    if (id == kClickSetOutput) {
        if (arg == "master") {
            c.hardware = kClickOnMaster;
            c.hardware_width = 2;
            return true;
        }
        const bool mono = arg.size() > 5 && arg.compare(arg.size() - 5, 5, " mono") == 0;
        const std::string n_text = mono ? arg.substr(0, arg.size() - 5) : arg;
        char* end = nullptr;
        const long n = n_text.empty() ? -1 : std::strtol(n_text.c_str(), &end, 10);
        const long width = mono ? 1 : 2;
        if (n_text.empty() || end == nullptr || *end != '\0' || n < 0 || n + width > outputs) {
            why = "the click plays on \"master\", a device output pair \"<n>\" or one output "
                  "\"<n> mono\", n from 0 to " + std::to_string(outputs - width) + "; \"" + arg +
                  "\" is not one";
            return false;
        }
        c.hardware = static_cast<std::uint16_t>(n);
        c.hardware_width = static_cast<std::uint8_t>(width);
        return true;
    }
    why = "not a click strip command: " + id;
    return false;
}

}  // namespace sonora::model
