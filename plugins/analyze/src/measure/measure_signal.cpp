// SPDX-License-Identifier: GPL-3.0-or-later
#include "measure_signal.h"

#include <algorithm>
#include <cmath>

namespace sonora::analyze::measure::detail {

namespace {

bool check_audio(const AudioView& a, std::string& error) {
    if (!a.samples || a.frames <= 0) {
        error = "audio: empty";
        return false;
    }
    if (a.channels < 1 || a.channels > 2) {
        error = "audio: only mono and stereo are measured";
        return false;
    }
    if (a.sample_rate < 8000 || a.sample_rate > 384000) {
        error = "audio: sample rate out of range";
        return false;
    }
    const long long n = a.frames * a.channels;
    for (long long i = 0; i < n; ++i) {
        if (!std::isfinite(a.samples[i])) {
            error = "audio: non-finite sample";
            return false;
        }
    }
    return true;
}

Segment cut(const AudioView& a, long long first, long long count) {
    Segment s;
    s.l.resize(static_cast<std::size_t>(count));
    s.r.resize(static_cast<std::size_t>(count));
    for (long long i = 0; i < count; ++i) {
        const float* f = a.samples + (first + i) * a.channels;
        s.l[static_cast<std::size_t>(i)] = f[0];
        s.r[static_cast<std::size_t>(i)] = a.channels == 2 ? f[1] : f[0];
    }
    return s;
}

}  // namespace

bool prepare_signal(const MeasureRequest& request, PreparedSignal& out, std::string& error) {
    const AudioView& a = request.audio;
    if (!check_audio(a, error)) return false;
    const double length_s = static_cast<double>(a.frames) / a.sample_rate;
    std::vector<Section> sections = request.sections;
    if (sections.empty()) sections.push_back(Section{0.0, length_s});

    PreparedSignal p;
    p.sample_rate = a.sample_rate;
    p.channels = a.channels;
    for (const Section& s : sections) {
        SectionRecord rec;
        if (!record_section(s, a.sample_rate, length_s, rec, error)) return false;
        const long long first = std::llround(s.start_s * a.sample_rate);
        const long long count = std::min(rec.frames, a.frames - first);
        if (count <= 0) {
            error = "section: no frames";
            return false;
        }
        p.segments.push_back(cut(a, first, count));
        p.records.push_back(rec);
    }
    out = std::move(p);
    return true;
}

}  // namespace sonora::analyze::measure::detail
