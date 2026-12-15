// SPDX-License-Identifier: GPL-3.0-or-later
#include "gr_audio.h"

#include <algorithm>
#include <cmath>

#include "sonora/audio_file_reader.h"
#include "sonora/analyze/tone_search.h"
#include "tone_audio.h"

namespace sonora::analyze::guitar_rebuild {

bool read_wav_stereo(const std::string& path, double first_s, double last_s, StereoBuffer& out, std::string& error) {
    sonora::AudioFileReader r;
    if (!r.open(path, error)) {
        error = path + ": " + error;
        return false;
    }
    const double rate = double(r.sample_rate());
    const std::int64_t first = static_cast<std::int64_t>(first_s * rate);
    std::int64_t last = last_s > 0.0 ? static_cast<std::int64_t>(last_s * rate) : r.frames();
    if (first >= r.frames() || (last_s > 0.0 && last > r.frames())) {
        error = path + ": the file is shorter than the part asked for";
        return false;
    }
    last = std::min(last, r.frames());
    const std::int64_t n = last - first;
    const std::size_t ch = std::max<std::size_t>(r.channels(), 1);
    std::vector<float> buf(static_cast<std::size_t>(n) * ch);
    if (r.read(first, n, buf.data()) != n) {
        error = path + ": read error";
        return false;
    }
    MonoBuffer a, b;
    a.sample_rate = b.sample_rate = rate;
    a.samples.resize(static_cast<std::size_t>(n));
    b.samples.resize(static_cast<std::size_t>(n));
    auto clean = [](float v) { return std::isfinite(v) ? v : 0.0f; };
    for (std::size_t i = 0; i < a.samples.size(); ++i) {
        a.samples[i] = clean(buf[i * ch]);
        b.samples[i] = ch > 1 ? clean(buf[i * ch + 1]) : a.samples[i];
    }
    MonoBuffer ra, rb;
    if (!tonematch::resample_mono(a, kRate, ra, error) || !tonematch::resample_mono(b, kRate, rb, error)) return false;
    out.rate = kRate;
    out.l = std::move(ra.samples);
    out.r = std::move(rb.samples);
    return true;
}

void keep_first_seconds(StereoBuffer& b, double seconds) {
    const std::size_t n = static_cast<std::size_t>(seconds * b.rate);
    if (b.l.size() > n) {
        b.l.resize(n);
        b.r.resize(n);
    }
}

void keep_loudest_seconds(StereoBuffer& b, double seconds) {
    const std::size_t n = static_cast<std::size_t>(seconds * b.rate);
    if (b.l.size() <= n) return;
    const std::size_t step = static_cast<std::size_t>(b.rate);
    std::size_t best = 0;
    double best_e = -1.0;
    for (std::size_t start = 0; start + n <= b.l.size(); start += step) {
        double e = 0.0;
        for (std::size_t i = start; i < start + n; i += 7) e += double(b.l[i]) * b.l[i] + double(b.r[i]) * b.r[i];
        if (e > best_e) best_e = e, best = start;
    }
    b.l = std::vector<float>(b.l.begin() + static_cast<std::ptrdiff_t>(best), b.l.begin() + static_cast<std::ptrdiff_t>(best + n));
    b.r = std::vector<float>(b.r.begin() + static_cast<std::ptrdiff_t>(best), b.r.begin() + static_cast<std::ptrdiff_t>(best + n));
}

}  // namespace sonora::analyze::guitar_rebuild
