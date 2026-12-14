// SPDX-License-Identifier: GPL-3.0-or-later
#include "tone_audio.h"

#include <algorithm>
#include <cstdint>

#include "sonora/dsp/fft.h"
#include "sonora/audio_file_reader.h"

namespace sonora::analyze::tonematch {

bool resample_mono(const MonoBuffer& in, double rate, MonoBuffer& out, std::string& error) {
    if (!(in.sample_rate > 0.0) || !(rate > 0.0)) {
        error = "resample: invalid sample rate";
        return false;
    }
    if (in.sample_rate == rate) {
        out = in;
        return true;
    }
    const double ratio = rate / in.sample_rate;
    // Below the narrower Nyquist, with a guard band for the transition.
    const double cutoff = std::min(1.0, ratio) * 0.95;
    const double half = 16.0 / cutoff;
    const double beta = sonora::dsp::kaiser_beta(90.0);
    const double kPi = 3.14159265358979323846;
    const std::int64_t n_in = static_cast<std::int64_t>(in.samples.size());
    const std::size_t n_out = static_cast<std::size_t>(std::floor(double(n_in) * ratio));
    MonoBuffer res;
    res.sample_rate = rate;
    res.samples.assign(n_out, 0.0f);
    for (std::size_t i = 0; i < n_out; ++i) {
        const double t = double(i) / ratio;
        const std::int64_t k0 = static_cast<std::int64_t>(std::ceil(t - half));
        const std::int64_t k1 = static_cast<std::int64_t>(std::floor(t + half));
        double acc = 0.0;
        for (std::int64_t k = std::max<std::int64_t>(k0, 0); k <= std::min(k1, n_in - 1); ++k) {
            const double d = double(k) - t;
            const double a = kPi * cutoff * d;
            const double sinc = std::fabs(a) < 1e-12 ? 1.0 : std::sin(a) / a;
            acc += double(in.samples[std::size_t(k)]) * cutoff * sinc * sonora::dsp::kaiser(d / half, beta);
        }
        res.samples[i] = static_cast<float>(acc);
    }
    out = std::move(res);
    return true;
}

double mean_square(const std::vector<float>& x, std::size_t begin, std::size_t end) {
    end = std::min(end, x.size());
    if (end <= begin) return 0.0;
    double s = 0.0;
    for (std::size_t i = begin; i < end; ++i) s += double(x[i]) * double(x[i]);
    return s / double(end - begin);
}

bool normalise_rms(std::vector<float>& x, double target_db) {
    const double ms = mean_square(x, 0, x.size());
    if (!std::isfinite(ms) || ms <= 1e-20) return false;
    const double g = std::pow(10.0, target_db / 20.0) / std::sqrt(ms);
    for (float& v : x) v = static_cast<float>(double(v) * g);
    return true;
}

// Frames [first, first + count) of a WAV, summed to mono, at the file's rate.
bool read_wav_mono(const std::string& path, double first_s, double last_s, MonoBuffer& out, std::string& error) {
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
    out.sample_rate = rate;
    out.samples.assign(static_cast<std::size_t>(n), 0.0f);
    for (std::size_t i = 0; i < out.samples.size(); ++i) {
        float s = 0.0f;
        for (std::size_t c = 0; c < ch; ++c) s += buf[i * ch + c];
        out.samples[i] = s / float(ch);
    }
    return true;
}

}  // namespace sonora::analyze::tonematch
