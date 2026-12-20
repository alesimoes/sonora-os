// SPDX-License-Identifier: GPL-3.0-or-later
#include "measure_cli.h"

#include <cstdio>
#include <algorithm>
#include <cstdlib>

#include "sonora/audio_file_reader.h"

namespace sonora::analyze::app {

namespace {

constexpr long long kReadChunk = 1 << 16;

bool parse_seconds(const std::string& s, double& out) {
    if (s.empty()) return false;
    char* end = nullptr;
    out = std::strtod(s.c_str(), &end);
    return *end == '\0';
}

}  // namespace

bool load_audio(const std::string& path, LoadedAudio& out, std::string& error) {
    AudioFileReader reader;
    if (!reader.open(path, error)) return false;
    const long long frames = reader.frames();
    const int channels = reader.channels();
    LoadedAudio a;
    a.samples.resize(static_cast<std::size_t>(frames) * channels);
    long long got = 0;
    while (got < frames) {
        const long long n = reader.read(got, std::min(kReadChunk, frames - got),
                                        a.samples.data() + got * channels);
        if (n < 0) {
            error = "read error";
            return false;
        }
        if (n == 0) break;
        got += n;
    }
    a.samples.resize(static_cast<std::size_t>(got) * channels);
    a.view.samples = a.samples.data();
    a.view.channels = channels;
    a.view.frames = got;
    a.view.sample_rate = static_cast<int>(reader.sample_rate());
    out = std::move(a);
    // The view points into a vector that moved: refresh it.
    out.view.samples = out.samples.data();
    return true;
}

bool parse_sections(const std::string& text, std::vector<measure::Section>& out,
                    std::string& error) {
    std::vector<measure::Section> v;
    std::size_t at = 0;
    while (at <= text.size()) {
        std::size_t comma = text.find(',', at);
        if (comma == std::string::npos) comma = text.size();
        const std::string item = text.substr(at, comma - at);
        const std::size_t colon = item.find(':');
        measure::Section s;
        if (colon == std::string::npos || !parse_seconds(item.substr(0, colon), s.start_s) ||
            !parse_seconds(item.substr(colon + 1), s.end_s)) {
            error = "--section wants t0:t1[,t0:t1...] in seconds, got '" + item + "'";
            return false;
        }
        if (!(s.start_s >= 0.0) || !(s.end_s > s.start_s)) {
            error = "--section '" + item + "': needs 0 <= start < end";
            return false;
        }
        v.push_back(s);
        at = comma + 1;
    }
    out = std::move(v);
    return true;
}

std::string label_of(const std::string& path) {
    const std::size_t slash = path.find_last_of("/\\");
    return slash == std::string::npos ? path : path.substr(slash + 1);
}

measure::MeasureRequest request_of(const LoadedAudio& audio, const std::string& source,
                                   const std::vector<measure::Section>& sections) {
    measure::MeasureRequest r;
    r.source = source;
    r.audio = audio.view;
    r.sections = sections;
    return r;
}

int print_report(const measure::MeasureReport& report) {
    std::string text, error;
    if (!measure::write_report(report, text, error)) {
        std::fprintf(stderr, "sonora-analyze: the report breaks its own schema: %s\n", error.c_str());
        return 1;
    }
    std::fputs(text.c_str(), stdout);
    if (text.empty() || text.back() != '\n') std::fputc('\n', stdout);
    return 0;
}

int usage_error(const char* usage, const std::string& why) {
    if (!why.empty()) std::fprintf(stderr, "sonora-analyze: %s\n", why.c_str());
    std::fprintf(stderr, "usage: %s\n", usage);
    return 2;
}

}  // namespace sonora::analyze::app
