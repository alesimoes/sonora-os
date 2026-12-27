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
// v34 -> v35 (ADR-0371): an audio track may carry "filters". 34 is another
// change's number; a file of 34 here holds nothing 33 did not.
bool v34_to_v35(json::Value& root, std::vector<Repair>& repairs, std::string& error);
// v36 -> v37 (ADR-0027 §10): every aux bus and the monitor bus carry
// "automation_mode" (session_file_strip_modes.cpp).
bool v36_to_v37(json::Value& root, std::vector<Repair>& repairs, std::string& error);
// v37 -> v38: an aux bus may carry "colour"; nothing is filled in.
bool v37_to_v38(json::Value& root, std::vector<Repair>& repairs, std::string& error);
// v38 -> v39 (ADR-0387): an audio track may carry "input_stage"
// (input_stage_io.cpp).
bool v38_to_v39(json::Value& root, std::vector<Repair>& repairs, std::string& error);

// A bus's "hardware", "hardware_width" and "implicit" read into `b`: the
// refusal, or empty, with `where` the key it names (session_file_paths.cpp).
std::string read_bus_path(const json::Value& v, Bus& b, std::string& where);
// The same keys written, each only when it says something.
void write_bus_path(const Bus& b, json::Value& v);

}  // namespace sonora::model::detail
