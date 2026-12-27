// SPDX-License-Identifier: GPL-3.0-or-later
#include "plugin_face_marks.h"

#include <cmath>
#include <cstdio>

#include "insert_controller.h"

namespace sonora::ui {

namespace {

constexpr int kMarks = 5;

}  // namespace

std::string face_mark(float value) {
    const bool kilo = std::fabs(value) >= 999.5f;
    const double v = kilo ? value / 1000.0 : value;
    const double a = std::fabs(v);
    // Two figures under ten, whole numbers above: a scale is read at a glance,
    // and the exact value is printed beside the knob.
    const int places = a >= 9.95 || a < 0.0005 ? 0 : a >= 0.995 ? 1 : 2;
    char buf[32];
    std::snprintf(buf, sizeof buf, "%.*f", places, v);
    std::string s = buf;
    if (s.find('.') != std::string::npos) {
        while (s.back() == '0') s.pop_back();
        if (s.back() == '.') s.pop_back();
    }
    if (s == "-0") s = "0";
    return kilo ? s + "k" : s;
}

std::vector<std::string> face_marks(const api::PluginInfo& plugin, const std::string& key) {
    std::vector<std::string> marks;
    for (const api::PluginParam& p : plugin.params) {
        if (p.key != key) continue;
        if (!std::isfinite(p.min) || !std::isfinite(p.max)) return marks;
        for (int i = 0; i < kMarks; ++i) {
            const float at = static_cast<float>(i) / static_cast<float>(kMarks - 1);
            // A VST3 parameter is normalised and its value reads in per cent
            // (param_text): so does its scale.
            marks.push_back(face_mark(plugin.format == api::PluginFormat::Vst3 ? at * 100.0f : param_value_at(p, at)));
        }
        return marks;
    }
    return marks;
}

}  // namespace sonora::ui
