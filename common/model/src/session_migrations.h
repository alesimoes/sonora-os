// SPDX-License-Identifier: GPL-3.0-or-later
//
// Migration steps kept out of session_file.cpp, which is over the size the
// code-structure rule allows; its kMigrations table names them in order.
#pragma once

#include <string>
#include <vector>

#include "sonora/json/json.h"
#include "sonora/model/session_file.h"

namespace sonora::model::detail {

// v27 -> v28 (ADR-0245): an audio track may carry "record_safe".
bool v27_to_v28(json::Value& root, std::vector<Repair>& repairs, std::string& error);
// v28 -> v29 (ADR-0247): the session may carry "key".
bool v28_to_v29(json::Value& root, std::vector<Repair>& repairs, std::string& error);

}  // namespace sonora::model::detail
