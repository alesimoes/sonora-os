// SPDX-License-Identifier: GPL-3.0-or-later
//
// The line reader shared by the remove-unused-audio texts (ADR-0358).
// Private to contracts/api/src.
#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace sonora::api::unused_text {

using LineFn = std::function<bool(std::string_view key, std::string_view value)>;

bool parse_u64(std::string_view s, uint64_t& out);
bool has_control(std::string_view s, bool tab_ok);
// Walks "key=value\n" lines after the "<format>=<n>" line (n >= 1); a value
// holds no control byte but a tab. False, with `why`, at the first fault.
bool for_each_line(std::string_view text, const char* format, std::string& why, const LineFn& fn);
// False, with `why`, the second time `seen` is set.
bool once(bool& seen, std::string_view key, const char* format, std::string& why);
// Exactly `fields` tab-split fields, the last taking the rest; empty if fewer.
std::vector<std::string_view> split_tabs(std::string_view s, std::size_t fields);
std::string header(const char* format);

}  // namespace sonora::api::unused_text
