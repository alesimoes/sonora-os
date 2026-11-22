// SPDX-License-Identifier: GPL-3.0-or-later
#include "line_reader.h"

namespace sonora::agent::mcp {

LineReader::Status LineReader::next(std::string& line) {
    line.clear();
    bool too_long = false;
    bool any = false;
    for (;;) {
        const int c = in_.get();
        if (c == std::char_traits<char>::eof()) {
            if (!any) return Status::Eof;
            break;
        }
        any = true;
        if (c == '\n') break;
        if (too_long) continue;
        if (line.size() >= max_bytes_) {
            too_long = true;
            line.clear();
            continue;
        }
        line += static_cast<char>(c);
    }
    if (too_long) return Status::TooLong;
    if (!line.empty() && line.back() == '\r') line.pop_back();
    return Status::Line;
}

}  // namespace sonora::agent::mcp
