// SPDX-License-Identifier: GPL-3.0-or-later
//
// Newline-delimited input with a cap. A client that never sends a newline
// must not grow the server's memory without bound.
#pragma once

#include <cstddef>
#include <istream>
#include <string>

namespace sonora::agent::mcp {

class LineReader {
public:
    enum class Status { Line, TooLong, Eof };

    LineReader(std::istream& in, std::size_t max_bytes)
        : in_(in), max_bytes_(max_bytes) {}

    // TooLong consumes the rest of the overlong line, so the next call
    // starts on the next message. A final line without a newline is a Line.
    Status next(std::string& line);

private:
    std::istream& in_;
    std::size_t max_bytes_;
};

}  // namespace sonora::agent::mcp
