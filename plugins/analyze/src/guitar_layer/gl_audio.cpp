// SPDX-License-Identifier: GPL-3.0-or-later
#include "gl_audio.h"

#include <algorithm>
#include <cmath>

#include "sonora/audio_file_reader.h"

namespace sonora::analyze::guitar_layer {

bool read_mid(const std::string& path, Mono& out, std::string& error) {
    sonora::AudioFileReader r;
    if (!r.open(path, error)) {
        error = path + ": " + error;
        return false;
    }
    const std::size_t ch = std::max<std::size_t>(r.channels(), 1);
    const std::int64_t n = r.frames();
    std::vector<float> buf(static_cast<std::size_t>(n) * ch);
    if (n > 0 && r.read(0, n, buf.data()) != n) {
        error = path + ": read error";
        return false;
    }
    out.rate = double(r.sample_rate());
    out.time_reference = r.time_reference();
    out.samples.assign(static_cast<std::size_t>(n), 0.0f);
    for (std::size_t i = 0; i < out.samples.size(); ++i) {
        double sum = 0.0;
        for (std::size_t c = 0; c < std::min<std::size_t>(ch, 2); ++c) {
            const float v = buf[i * ch + c];
            sum += std::isfinite(v) ? v : 0.0f;
        }
        out.samples[i] = static_cast<float>(sum / double(std::min<std::size_t>(ch, 2)));
    }
    return true;
}

double rms_db(const Mono& m, std::size_t first, std::size_t last) {
    last = std::min(last, m.size());
    if (first >= last) return -200.0;
    double e = 0.0;
    for (std::size_t i = first; i < last; ++i) e += double(m.samples[i]) * m.samples[i];
    e /= double(last - first);
    return e > 1e-20 ? 10.0 * std::log10(e) : -200.0;
}

}  // namespace sonora::analyze::guitar_layer
