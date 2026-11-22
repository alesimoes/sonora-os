// SPDX-License-Identifier: GPL-3.0-or-later
//
// mix.refx.register (ADR-0349, protocol 116): how the interface and the mix
// agent hand the engine the numbers of a reference style (ADR-0346), so that
// mix.plan.propose `;style=refx:<tag>` finds it. The argument is the tag and
// seven numbers in physical units, nothing else: the report, the reference's
// audio and its path never cross the wire (ADR-0339 privacy). The style lives
// in the engine until the session closes.
//
//   Command "mix.refx.register"  argument encode_ref_style(); Ok's message
//                                is the style id and its kind
//                                ("refx:r0123456789ab plate"). Failed with
//                                the engine's words for a value outside
//                                Sonora Reverb's range: never clamped.
//
// Only an engine announcing mix.assist (ADR-0307) runs it.
#pragma once

#include <string>

#include "sonora/api/messages.h"

namespace sonora::api {

inline constexpr const char* kCommandRegisterRefStyle = "mix.refx.register";

// Units as RefStyleValues (engine/control ref_style.h). The decoder checks
// the shape and that each number is finite; the ranges are the engine's.
struct RefStyleRegistration {
    std::string tag;            // is_refx_style_id("refx:" + tag)
    double decay_s = 0.0;
    double predelay_ms = 0.0;
    double size = 0.0;          // [0, 1]
    double low_cut_hz = 0.0;
    double high_cut_hz = 0.0;
    double width = 0.0;         // [0, 1]
    double wet_db = 0.0;        // the send under the dry source

    bool operator==(const RefStyleRegistration& o) const {
        return tag == o.tag && decay_s == o.decay_s && predelay_ms == o.predelay_ms &&
               size == o.size && low_cut_hz == o.low_cut_hz && high_cut_hz == o.high_cut_hz &&
               width == o.width && wet_db == o.wet_db;
    }
};

// "tag=<tag>;decay_s=<n>;predelay_ms=<n>;size=<n>;low_cut_hz=<n>;
// high_cut_hz=<n>;width=<n>;wet_db=<n>", numbers in the C locale's "%.17g"
// so a decode gives back the same doubles.
std::string encode_ref_style(const RefStyleRegistration& style);
// False, with `why`, for a bad tag, a missing, repeated or unknown key, or a
// number that does not parse or is not finite.
bool decode_ref_style(const std::string& text, RefStyleRegistration& out, std::string& why);

inline CommandRequest register_ref_style_request(const RefStyleRegistration& style) {
    CommandRequest r;
    r.command = kCommandRegisterRefStyle;
    r.argument = encode_ref_style(style);
    return r;
}

}  // namespace sonora::api
