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
// v29 -> v30 (ADR-0273): an output path may be mono, start on any output and
// be implicit.
bool v29_to_v30(json::Value& root, std::vector<Repair>& repairs, std::string& error);
// v30 -> v31 (ADR-0287): a track may be in more than one group.
bool v30_to_v31(json::Value& root, std::vector<Repair>& repairs, std::string& error);
// v31 -> v32 (ADR-0289): an audio track may carry "input_unit".
bool v31_to_v32(json::Value& root, std::vector<Repair>& repairs, std::string& error);
// v32 -> v33 (ADR-0355): the session may carry "click".
bool v32_to_v33(json::Value& root, std::vector<Repair>& repairs, std::string& error);
// v33 -> v34 (ADR-0011 Amendment 5): the colour processors' absent Quality.
bool v33_to_v34(json::Value& root, std::vector<Repair>& repairs, std::string& error);

// A bus's "hardware", "hardware_width" and "implicit" read into `b`: the
// refusal, or empty, with `where` the key it names (session_file_paths.cpp).
std::string read_bus_path(const json::Value& v, Bus& b, std::string& where);
// The same keys written, each only when it says something.
void write_bus_path(const Bus& b, json::Value& v);

}  // namespace sonora::model::detail
