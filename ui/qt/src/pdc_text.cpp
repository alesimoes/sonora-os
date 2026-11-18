// SPDX-License-Identifier: GPL-3.0-or-later
#include "pdc_text.h"

#include <cstdio>

namespace sonora::ui {

namespace {

std::string ms_text(int64_t frames, uint32_t rate) {
    char buf[32];
    std::snprintf(buf, sizeof buf, "%.1f ms", static_cast<double>(frames) * 1000.0 / rate);
    return buf;
}

}  // namespace

StripPdc strip_pdc(int64_t own, int64_t compensation, uint32_t rate) {
    StripPdc out;
    if (own < 0) {
        out.text = "dly \xe2\x80\x93";
        out.note = "No engine data for this strip's plug-in delay";
        return out;
    }
    out.text = "dly " + std::to_string(own);
    if (rate != 0) out.text += " \xc2\xb7 " + ms_text(own, rate);
    out.note = "Plug-in delay on this strip: " + std::to_string(own) + " frames" +
               (rate != 0 ? ", " + ms_text(own, rate) : std::string());
    if (compensation >= 0) {
        out.note += ". The session aligns every path to " + std::to_string(compensation) + " frames" +
                    (rate != 0 ? ", " + ms_text(compensation, rate) : std::string());
    }
    return out;
}

}  // namespace sonora::ui
