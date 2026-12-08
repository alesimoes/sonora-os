// SPDX-License-Identifier: GPL-3.0-or-later
#include "pitch_copy.h"

#include <algorithm>
#include <cerrno>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace sonora::pitch_copy {

namespace {

std::string file_safe(std::string name) {
    for (char& c : name) {
        if (c == '/' || c == '\\' || c == ':') c = '_';
    }
    return name;
}

// The gain line's level at source frame `src`, linear in amplitude between
// points and held outside them: the engine's reading, as sample.edit's.
float line_db_at(const std::vector<model::GainPoint>& line, model::Frames src) {
    if (src <= line.front().at) return line.front().db;
    if (src >= line.back().at) return line.back().db;
    std::size_t hi = 1;
    while (line[hi].at <= src) ++hi;
    const model::GainPoint& a = line[hi - 1];
    const model::GainPoint& b = line[hi];
    const double ga = std::pow(10.0, a.db / 20.0), gb = std::pow(10.0, b.db / 20.0);
    const double x = static_cast<double>(src - a.at) / static_cast<double>(b.at - a.at);
    return static_cast<float>(20.0 * std::log10(ga + x * (gb - ga)));
}

}  // namespace

Found find_region(const model::Snapshot& now, model::Id id) {
    Found f;
    for (const auto& t : now.edit->tracks) {
        for (const auto& p : t->playlists) {
            for (const model::Region& r : p->regions) {
                if (r.id == id) f = Found{t.get(), p.get(), &r};
            }
        }
    }
    return f;
}

std::vector<model::GainPoint> shifted_line(const std::vector<model::GainPoint>& line,
                                           model::Frames s0) {
    std::vector<model::GainPoint> out;
    if (line.empty()) return out;
    if (s0 > 0 && line.front().at < s0) out.push_back({0, line_db_at(line, s0)});
    for (const model::GainPoint& p : line) {
        if (p.at < s0 || (p.at == s0 && !out.empty())) continue;
        out.push_back({p.at - s0, p.db});
    }
    return out;
}

bool write_window(WavWriter& writer, const pitch::Planar& audio, bool clamp) {
    const std::size_t nch = audio.size();
    const std::size_t total = audio[0].size();
    std::vector<float> mix(static_cast<std::size_t>(kBlock) * nch);
    for (std::size_t b0 = 0; b0 < total; b0 += kBlock) {
        const std::size_t n = std::min<std::size_t>(kBlock, total - b0);
        for (std::size_t i = 0; i < n; ++i) {
            for (std::size_t c = 0; c < nch; ++c) {
                const float v = audio[c][b0 + i];
                mix[i * nch + c] = clamp ? std::clamp(v, -1.0f, 1.0f) : v;
            }
        }
        if (!writer.write(mix.data(), n)) return false;
    }
    return true;
}

bool open_copy(WavWriter& writer, const std::string& dir, const std::string& track,
               const model::Snapshot& now, std::uint16_t nch, WavWriter::Format format,
               std::uint64_t origin, std::string& file, std::string& why) {
    for (int n = 1; n <= 9999; ++n) {
        char digits[16];
        std::snprintf(digits, sizeof digits, "%02d", n);
        file = file_safe(track) + "_pitch_" + digits + ".wav";
        if (writer.open(dir + "/" + file, now.settings.sample_rate, nch, format, origin)) return true;
        if (errno != EEXIST) {
            why = "cannot create " + file + ": " + std::strerror(errno);
            return false;
        }
    }
    why = "no free pitch file name for " + track;
    return false;
}

}  // namespace sonora::pitch_copy
