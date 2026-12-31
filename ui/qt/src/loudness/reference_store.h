// SPDX-License-Identifier: GPL-3.0-or-later
//
// `<session folder>/reference_curves.json`, schema sonora.refcurves/1
// (ADR-0419): paths and curves, never audio, and the view last used. Written
// whole, to a temporary file first. A refused file is left as it is.
#pragma once

#include <string>
#include <vector>

#include "loudness/reference_types.h"

namespace sonora::ui {

struct StoredReferences {
    int view = 0;   // 0 meters, 1 reference
    std::vector<ReferenceEntry> entries;
};

inline constexpr const char* kReferenceFileName = "reference_curves.json";

std::string encode_references(const StoredReferences& stored);
// False, with `why`, for another schema or a number that is not one.
bool decode_references(const std::string& text, StoredReferences& out, std::string& why);

enum class ReferenceLoad { Loaded, Absent, Refused };
// `folder` is UTF-8.
ReferenceLoad load_references(const std::string& folder, StoredReferences& out, std::string& why);
bool save_references(const std::string& folder, const StoredReferences& stored, std::string& why);

}  // namespace sonora::ui
