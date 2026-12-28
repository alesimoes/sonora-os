// SPDX-License-Identifier: GPL-3.0-or-later
#include "kit_audio.h"

#include <algorithm>
#include <cmath>
#include <filesystem>

#include "sonora/wav_reader.h"
#include "sonora/wav_writer.h"
#include "tone_audio.h"

namespace sonora::analyze::drumkit_extract {

bool finish_audio(Audio& a, std::string& error) {
    if (a.channels < 1 || a.channels > 2 || a.rate == 0 || a.frames() == 0) {
        error = "drum-kit: needs a mono or stereo file with audio in it";
        return false;
    }
    if (double(a.frames()) > kMaxSourceSeconds * a.rate) {
        error = "drum-kit: the file is longer than 20 minutes; choose a shorter one";
        return false;
    }
    for (float& v : a.interleaved)
        if (!std::isfinite(v)) v = 0.0f;
    MonoBuffer in, out;
    in.sample_rate = a.rate;
    in.samples.resize(static_cast<std::size_t>(a.frames()));
    const std::size_t ch = static_cast<std::size_t>(a.channels);
    for (std::size_t i = 0; i < in.samples.size(); ++i) {
        float s = 0.0f;
        for (std::size_t c = 0; c < ch; ++c) s += a.interleaved[i * ch + c];
        in.samples[i] = s / static_cast<float>(ch);
    }
    if (!tonematch::resample_mono(in, tonematch::kAnalysisRate, out, error)) return false;
    a.mono = std::move(out.samples);
    return true;
}

bool load_audio(const std::string& path, Audio& a, std::string& error) {
    WavReader r;
    if (!r.open(path, error)) {
        error = path + ": " + error;
        return false;
    }
    a = Audio{};
    a.rate = r.sample_rate();
    a.channels = r.channels();
    if (a.channels < 1 || a.channels > 2 || r.frames() <= 0 || double(r.frames()) > kMaxSourceSeconds * a.rate) {
        error = path + ": needs a mono or stereo file of at most 20 minutes, with audio in it";
        return false;
    }
    a.interleaved.resize(static_cast<std::size_t>(r.frames()) * static_cast<std::size_t>(a.channels));
    if (r.read(0, r.frames(), a.interleaved.data()) != r.frames()) {
        error = path + ": read error";
        return false;
    }
    return finish_audio(a, error);
}

bool write_audio(const std::string& path, std::uint32_t rate, int channels, const std::vector<float>& interleaved,
                 std::string& error) {
    std::error_code ec;
    std::filesystem::remove(path, ec);
    WavWriter w;
    const std::size_t frames = interleaved.size() / static_cast<std::size_t>(channels);
    if (!w.open(path, rate, static_cast<std::uint16_t>(channels), WavWriter::Format::Float32, 0) ||
        !w.write(interleaved.data(), frames) || !w.close()) {
        error = path + ": cannot write";
        std::filesystem::remove(path, ec);
        return false;
    }
    return true;
}

std::uint32_t flat_top_run(const Audio& a, std::size_t begin48, std::size_t len48) {
    const double to_source = double(a.rate) / tonematch::kAnalysisRate;
    const std::size_t ch = static_cast<std::size_t>(a.channels), frames = static_cast<std::size_t>(a.frames());
    const std::size_t lo = std::min(frames, static_cast<std::size_t>(double(begin48) * to_source));
    const std::size_t hi = std::min(frames, static_cast<std::size_t>(double(begin48 + len48) * to_source));
    std::uint32_t best = 0;
    for (std::size_t c = 0; c < ch; ++c) {
        float peak = 0.0f;
        for (std::size_t i = lo; i < hi; ++i) peak = std::max(peak, std::fabs(a.interleaved[i * ch + c]));
        if (peak < 0.5f) continue;
        // Tight: a 55 Hz sine's own crest already has one sample within 1e-5.
        const float ceiling = peak * (1.0f - 1e-5f);
        std::uint32_t run = 0;
        for (std::size_t i = lo; i < hi; ++i) {
            run = std::fabs(a.interleaved[i * ch + c]) >= ceiling ? run + 1 : 0;
            best = std::max(best, run);
        }
    }
    return best;
}

}  // namespace sonora::analyze::drumkit_extract
