// SPDX-License-Identifier: GPL-3.0-or-later
//
// The strip's input stage as JSON (ADR-0387), shared by the session file
// and the operation codec: {"trim_db": .., "invert": ..}, written only when
// not the default so older bytes stay as they were.
#pragma once

#include <string>

#include "sonora/json/json.h"
#include "sonora/model/input_stage.h"

namespace sonora::model::detail {

json::Value input_stage_value(const InputStage& s);
// Empty on success, else why, with `where` the key under "input_stage". The
// trim must be in range, and the default is refused: it has one spelling,
// no key.
std::string read_input_stage(const json::Value& v, InputStage& out, std::string& where);

}  // namespace sonora::model::detail
