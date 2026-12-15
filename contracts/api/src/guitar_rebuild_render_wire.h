// SPDX-License-Identifier: GPL-3.0-or-later
//
// The JSON form of a Guitar Rebuild render reference (ADR-0379 §6).
#pragma once

#include <string>

#include "json_lite.h"
#include "sonora/api/guitar_rebuild.h"

namespace sonora::api {

void write_rebuild_render(std::string& o, const RebuildRender& r);
// Shape only; ranges are validate_rebuild_render's.
bool read_rebuild_render(const json_lite::Value& v, RebuildRender& out, std::string& why);

}  // namespace sonora::api
