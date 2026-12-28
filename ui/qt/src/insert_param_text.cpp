// SPDX-License-Identifier: GPL-3.0-or-later
#include "insert_param_text.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>

#include "insert_controller.h"

namespace sonora::ui {

namespace {

std::string lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

std::string trimmed(const std::string& s) {
    const auto first = s.find_first_not_of(" \t");
    if (first == std::string::npos) return {};
    return s.substr(first, s.find_last_not_of(" \t") - first + 1);
}

ParamTextResult refuse(const std::string& name, const std::string& what) {
    ParamTextResult r;
    r.why = name + ": " + what;
    return r;
}

ParamTextResult accept(float value) {
    ParamTextResult r;
    r.ok = true;
    r.value = value;
    return r;
}

std::string range_words(const api::PluginInfo& plugin, const api::PluginParam& p) {
    return param_text(plugin, p, p.min) + " to " + param_text(plugin, p, p.max);
}

// A stepped value is named by what the readout shows for it, in any case.
ParamTextResult parse_stepped(const api::PluginInfo& plugin, const api::PluginParam& p,
                              const std::string& text) {
    const int steps = param_step(p, p.max) + 1;
    const std::string want = lower(text);
    for (int i = 0; i < steps; ++i) {
        const float v = param_step_value(p, i);
        if (lower(param_text(plugin, p, v)) == want) return accept(v);
    }
    return refuse(p.name, "\"" + text + "\" is not one of its values");
}

// The number at the front and what follows it, which is the unit.
bool split_number(const std::string& text, double& number, std::string& unit) {
    std::string t = text;
    std::replace(t.begin(), t.end(), ',', '.');
    char* end = nullptr;
    number = std::strtod(t.c_str(), &end);
    if (end == t.c_str() || !std::isfinite(number)) return false;
    unit = lower(trimmed(std::string(end)));
    return true;
}

// Scale of the typed unit against the parameter's own, or false when the
// two are not the same thing. Hz takes a k prefix, as an engineer types it.
bool unit_scale(const std::string& typed, const std::string& own, double& scale) {
    scale = 1.0;
    const std::string want = lower(own);
    if (typed.empty() || typed == want) return true;
    if (want == "hz" && (typed == "khz" || typed == "k")) {
        scale = 1000.0;
        return true;
    }
    return false;
}

// dB is read in tenths, with the hundredth only where one was set (-0.25).
int db_decimals(float a) {
    const long hundredths = std::lround(static_cast<double>(a) * 100.0);
    return hundredths < 1000 && hundredths % 10 != 0 ? 2 : 1;
}

int decimals_for(float a, const std::string& unit) {
    if (unit == "dB") return db_decimals(a);
    if (a < 0.0005f) return 0;
    if (unit == "%") return std::fabs(a - std::round(a)) < 0.05f ? 0 : 1;
    if (unit == "ct") return 1;
    if (unit == "oct") return 2;
    return a >= 100.0f ? 0 : a >= 10.0f ? 1 : a >= 0.1f ? 2 : 3;
}

}  // namespace

std::string param_number(float value, const std::string& unit) {
    const int decimals = decimals_for(std::fabs(value), unit);
    // Never "-0.0": a value that rounds to zero reads as zero.
    if (std::fabs(value) < 0.5f * std::pow(10.0f, static_cast<float>(-decimals))) value = 0.0f;
    char buf[32];
    std::snprintf(buf, sizeof buf, "%.*f", decimals, static_cast<double>(value));
    return buf;
}

ParamTextResult parse_param_text(const api::PluginInfo& plugin, const api::PluginParam& p,
                                 const std::string& text) {
    const std::string t = trimmed(text);
    if (t.empty()) return refuse(p.name, "type a value");
    if (param_step(p, p.min) >= 0) return parse_stepped(plugin, p, t);
    // A filter whose travel ends in "off" takes the word back.
    if (lower(t) == "off") {
        for (const float end : {p.min, p.max}) {
            if (param_text(plugin, p, end) == "off") return accept(end);
        }
    }

    double number = 0.0;
    std::string unit;
    if (!split_number(t, number, unit)) return refuse(p.name, "\"" + text + "\" is not a number");

    // A VST3 value is normalised and only ever shown as a percentage of
    // the travel: that is the unit it can be typed in.
    if (plugin.format == api::PluginFormat::Vst3) {
        if (!unit.empty() && unit != "%") return refuse(p.name, "type a percentage, \"" + text + "\" has another unit");
        if (number < 0.0 || number > 100.0) return refuse(p.name, "outside 0 % to 100 %");
        return accept(param_value_at(p, static_cast<float>(number / 100.0)));
    }
    double scale = 1.0;
    if (!unit_scale(unit, p.unit, scale)) {
        return refuse(p.name, "\"" + text + "\" is not in " + (p.unit.empty() ? "a plain number" : p.unit));
    }
    const double value = number * scale;
    // Float round-off only: a value outside the range by more is refused.
    const double slack = 1e-6 * std::max(1.0, std::fabs(static_cast<double>(p.max - p.min)));
    if (value < static_cast<double>(p.min) - slack || value > static_cast<double>(p.max) + slack) {
        return refuse(p.name, "outside " + range_words(plugin, p));
    }
    return accept(std::clamp(static_cast<float>(value), p.min, p.max));
}

}  // namespace sonora::ui
