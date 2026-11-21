// SPDX-License-Identifier: GPL-3.0-or-later
//
// What the two process runners of the Tone Match window share (the chain
// search and the neural fit): where the analyzer is, scratch files in the
// temp dir, reading what it wrote. Control-thread code; allocates.
#pragma once

#include <cstddef>
#include <string>
#include <utility>
#include <vector>

namespace sonora::ui_tone_match {

// `given`, else env SONORA_ANALYZE_EXE, else next to the running binary.
std::string resolve_analyzer(const std::string& given);
// A unique path in the temp dir, "sonora-tonematch-<tag>-...<ext>".
std::string scratch_path(const char* tag, const char* ext);
std::string read_whole_file(const std::string& path);
// The first line with something on it, right-trimmed.
std::string first_text_line(const std::string& text);

// Reads what a file has gained since the last call, so a long fit's stdout is
// never read twice. Returns whole lines only; a partial last line waits.
class TailReader {
public:
    explicit TailReader(std::string path) : path_(std::move(path)) {}
    // Appends the complete new lines to `lines`.
    void read(std::vector<std::string>& lines);
    void reset() { offset_ = 0; carry_.clear(); }

private:
    std::string path_;
    std::size_t offset_ = 0;
    std::string carry_;
};

}  // namespace sonora::ui_tone_match
