// SPDX-License-Identifier: GPL-3.0-or-later
#include "ranges.h"

#include <cmath>
#include <cstdio>

#include "refusal.h"

namespace sonora::agent::policy {
namespace {

std::string num(double v) {
    char buf[32];
    std::snprintf(buf, sizeof buf, "%g", v);
    return buf;
}

ssp::Admission refuse(const std::string& message) {
    return ssp::Admission{false, kWordPolicy, message};
}

ssp::Admission in_range(const char* what, const char* unit, Range r, double v) {
    if (std::isfinite(v) && v >= r.min && v <= r.max) return {};
    return refuse(std::string(what) + " must be within " + num(r.min) + ".." +
                  num(r.max) + " " + unit + ", got " + num(v));
}

ssp::Admission at_most(const char* what, const char* unit, double max, double v) {
    if (std::isfinite(v) && v <= max) return {};
    return refuse(std::string(what) + " must be <= " + num(max) + " " + unit +
                  ", got " + num(v));
}

}  // namespace

ssp::Admission check_fader_db(const Limits& l, StripKind kind, double db) {
    if (kind == StripKind::Master)
        return in_range("master fader", "dB", l.master_fader_db, db);
    return in_range("fader", "dB", l.track_fader_db, db);
}

ssp::Admission check_send_db(const Limits& l, double db) {
    return in_range("send level", "dB", l.send_db, db);
}

ssp::Admission check_eq_gain_db(const Limits& l, bool on_master, double db) {
    const double m = on_master ? l.max_eq_gain_master_db : l.max_eq_gain_db;
    return in_range(on_master ? "EQ band gain on Master" : "EQ band gain", "dB",
                    Range{-m, m}, db);
}

ssp::Admission check_makeup_db(const Limits& l, double db) {
    return at_most("make-up gain", "dB", l.max_makeup_db, db);
}

ssp::Admission check_ceiling_dbtp(const Limits& l, double dbtp) {
    return at_most("limiter ceiling", "dBTP", l.max_ceiling_dbtp, dbtp);
}

ssp::Admission check_wet_pct(const Limits& l, bool on_return, double pct) {
    const double max = on_return ? l.max_wet_return_pct : l.max_wet_insert_pct;
    return in_range(on_return ? "wet on a return" : "wet on an insert", "%",
                    Range{0.0, max}, pct);
}

ssp::Admission check_return_highpass_hz(const Limits& l, double hz) {
    if (std::isfinite(hz) && hz >= l.min_return_highpass_hz) return {};
    return refuse("return high-pass must be >= " + num(l.min_return_highpass_hz) +
                  " Hz, got " + num(hz));
}

ssp::Admission StripChangeBudget::check(const std::string& strip, double from_db,
                                        double to_db) const {
    const double move = std::fabs(to_db - from_db);
    const auto it = spent_.find(strip);
    const double before = it == spent_.end() ? 0.0 : it->second;
    if (std::isfinite(move) && before + move <= limits_.max_strip_change_db)
        return {};
    return refuse("fader moves on one strip are capped at " +
                  num(limits_.max_strip_change_db) + " dB per session; " +
                  num(limits_.max_strip_change_db - before) + " dB left");
}

void StripChangeBudget::spend(const std::string& strip, double from_db,
                              double to_db) {
    spent_[strip] += std::fabs(to_db - from_db);
}

}  // namespace sonora::agent::policy
