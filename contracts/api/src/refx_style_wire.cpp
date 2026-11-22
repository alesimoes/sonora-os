// SPDX-License-Identifier: GPL-3.0-or-later
//
// mix.refx.register's argument (ADR-0349, protocol 116). Its own file so
// mix_assist_wire.cpp does not grow.
#include "sonora/api/refx_style.h"

#include <cerrno>
#include <clocale>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>

#include "sonora/api/mix_assist.h"

namespace sonora::api {

namespace {

struct Field {
    const char* key;
    double RefStyleRegistration::*value;
};

constexpr Field kFields[] = {
    {"decay_s", &RefStyleRegistration::decay_s},
    {"predelay_ms", &RefStyleRegistration::predelay_ms},
    {"size", &RefStyleRegistration::size},
    {"low_cut_hz", &RefStyleRegistration::low_cut_hz},
    {"high_cut_hz", &RefStyleRegistration::high_cut_hz},
    {"width", &RefStyleRegistration::width},
    {"wet_db", &RefStyleRegistration::wet_db},
};
constexpr std::size_t kFieldCount = sizeof kFields / sizeof kFields[0];

// The interface runs under a user locale (Qt sets LC_ALL from the
// environment), whose decimal separator may be a comma; the wire is always
// '.', so it is written and read without the locale's help.
char decimal_point() {
    const std::lconv* l = std::localeconv();
    return l && l->decimal_point && l->decimal_point[0] ? l->decimal_point[0] : '.';
}

std::string number_text(double v) {
    char buf[40];
    std::snprintf(buf, sizeof buf, "%.17g", v);
    std::string s(buf);
    const char dp = decimal_point();
    if (dp != '.')
        for (char& c : s)
            if (c == dp) c = '.';
    return s;
}

bool parse_number(const std::string& text, double& out) {
    if (text.empty() || text.size() > 32) return false;
    for (const char c : text)
        if (!((c >= '0' && c <= '9') || c == '.' || c == '-' || c == '+' || c == 'e' || c == 'E'))
            return false;
    std::string local = text;
    const char dp = decimal_point();
    if (dp != '.')
        for (char& c : local)
            if (c == '.') c = dp;
    char* end = nullptr;
    errno = 0;
    out = std::strtod(local.c_str(), &end);
    return *end == '\0' && errno == 0 && std::isfinite(out);
}

}  // namespace

std::string encode_ref_style(const RefStyleRegistration& style) {
    std::string out = "tag=" + style.tag;
    for (const Field& f : kFields) out += std::string(";") + f.key + "=" + number_text(style.*f.value);
    return out;
}

bool decode_ref_style(const std::string& text, RefStyleRegistration& out, std::string& why) {
    RefStyleRegistration got;
    bool have_tag = false;
    bool have[kFieldCount] = {};
    std::size_t at = 0;
    while (at <= text.size()) {
        const std::size_t semi = text.find(';', at);
        const std::string item = text.substr(at, semi == std::string::npos ? std::string::npos : semi - at);
        const std::size_t eq = item.find('=');
        if (eq == std::string::npos) {
            why = "mix.refx.register: \"" + item + "\" is not key=value";
            return false;
        }
        const std::string key = item.substr(0, eq), value = item.substr(eq + 1);
        if (key == "tag") {
            if (have_tag) {
                why = "mix.refx.register: tag given twice";
                return false;
            }
            if (!is_refx_style_id(std::string(kRefxStylePrefix) + value)) {
                why = "mix.refx.register: the tag is 1 to 27 lower-case letters, digits or '_'";
                return false;
            }
            got.tag = value;
            have_tag = true;
        } else {
            std::size_t i = 0;
            while (i < kFieldCount && key != kFields[i].key) ++i;
            if (i == kFieldCount) {
                why = "mix.refx.register: unknown key \"" + key + "\"";
                return false;
            }
            if (have[i]) {
                why = "mix.refx.register: " + key + " given twice";
                return false;
            }
            if (!parse_number(value, got.*kFields[i].value)) {
                why = "mix.refx.register: " + key + " is a finite number, not \"" + value + "\"";
                return false;
            }
            have[i] = true;
        }
        if (semi == std::string::npos) break;
        at = semi + 1;
    }
    if (!have_tag) {
        why = "mix.refx.register: no tag";
        return false;
    }
    for (std::size_t i = 0; i < kFieldCount; ++i)
        if (!have[i]) {
            why = std::string("mix.refx.register: no ") + kFields[i].key;
            return false;
        }
    out = got;
    return true;
}

}  // namespace sonora::api
