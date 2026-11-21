// SPDX-License-Identifier: GPL-3.0-or-later
//
// `sonora.preset/1` on disk (ADR-0330 §2). Strict: unknown keys, wrong
// types, missing fields, a newer version, a file over 256 KB and a content
// hash that does not match are all refused with the field and the reason.
// A refused file yields no Preset at all: never loaded in part.
//
// Canonical form: common/json's writer over members built in the ADR's key
// order, tags, params and metrics sorted, the chain sorted by slot. The same
// Preset always gives the same bytes, and `sha256` is the SHA-256 of those
// bytes written without the `sha256` member.
#pragma once

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

#include "sonora/presets/preset.h"

namespace sonora::presets {

inline constexpr std::size_t kMaxFileBytes = std::size_t{256} * 1024;

// One refusal: `field` is a dotted path ("chain[2].params.gain"), empty for
// the whole document.
struct FieldError {
    std::string field;
    std::string reason;
};
using Errors = std::vector<FieldError>;

// "field: reason; field: reason" for a status line or a greyed list entry.
std::string describe(const Errors& errors);

// Structure only (types, required keys, enums, hash, caps on the bytes).
// The policy checks that need the plugin catalog are validate() in
// preset_validate.h; load_preset() there runs both.
bool parse_preset(std::string_view bytes, Preset& out, Errors& errors);

// Canonical bytes with the `sha256` member. False only when a number has no
// JSON form (a non-finite float), named in `errors`.
bool write_preset(const Preset& p, std::string& out, Errors& errors);

// The content hash write_preset() stores; empty on the same failure.
std::string content_sha256(const Preset& p);

}  // namespace sonora::presets
