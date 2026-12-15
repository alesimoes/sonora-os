// SPDX-License-Identifier: GPL-3.0-or-later
//
// The JSON form of a Guitar Rebuild fine curve, shared by the proposal's
// writer and reader: {"points_per_octave":96,"db":[...]}.
#pragma once

#include <string>

#include "json_lite.h"
#include "sonora/api/guitar_rebuild_curve.h"

namespace sonora::api {

void write_rebuild_curve(std::string& o, const RebuildCurve& c);
// Shape only (keys, types, the point cap); ranges are validate_rebuild_curve's.
bool read_rebuild_curve(const json_lite::Value& v, const char* where, RebuildCurve& out,
                        std::string& why);

}  // namespace sonora::api
