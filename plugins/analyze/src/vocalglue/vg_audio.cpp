// SPDX-License-Identifier: GPL-3.0-or-later
#include "vg_audio.h"

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <system_error>

#include "sonora/audio_file_reader.h"
#include "sonora/wav_writer.h"

namespace sonora::analyze::vocalglue {

namespace fs = std::filesystem;

bool read_mono_file(const std::string& path, double first_s, double last_s, MonoBuffer& out, std::string& error) {
    AudioFileReader r;
    std::string why;
    if (!r.open(path, why)) {
        error = path + ": " + why;
        return false;
    }
    const double rate = double(r.sample_rate());
    const std::int64_t first = static_cast<std::int64_t>(first_s * rate);
    const std::int64_t last = last_s > 0.0 ? static_cast<std::int64_t>(last_s * rate) : r.frames();
    if (first >= r.frames() || (last_s > 0.0 && last > r.frames())) {
        error = path + ": the file is shorter than the part asked for";
        return false;
    }
    const std::int64_t n = last - first;
    if (n <= 0) {
        error = path + ": no audio";
        return false;
    }
    const std::size_t ch = std::max<std::size_t>(r.channels(), 1);
    out.sample_rate = rate;
    out.samples.assign(static_cast<std::size_t>(n), 0.0f);
    // In blocks: a 4-minute stereo file is 90 MB of floats if read at once.
    constexpr std::int64_t kBlock = 65536;
    std::vector<float> buf(static_cast<std::size_t>(kBlock) * ch);
    for (std::int64_t pos = 0; pos < n; pos += kBlock) {
        const std::int64_t want = std::min(kBlock, n - pos);
        if (r.read(first + pos, want, buf.data()) != want) {
            error = path + ": read error";
            return false;
        }
        for (std::int64_t i = 0; i < want; ++i) {
            float s = 0.0f;
            for (std::size_t c = 0; c < ch; ++c) s += buf[static_cast<std::size_t>(i) * ch + c];
            out.samples[static_cast<std::size_t>(pos + i)] = s / float(ch);
        }
    }
    return true;
}

bool same_file(const std::string& a, const std::string& b) {
    std::error_code ec;
    if (fs::exists(a, ec) && fs::exists(b, ec)) {
        const bool eq = fs::equivalent(a, b, ec);
        if (!ec) return eq;
    }
    return fs::weakly_canonical(a, ec) == fs::weakly_canonical(b, ec);
}

bool write_wav_float(const std::string& path, const std::string& protect, double sample_rate,
                     const std::vector<const std::vector<float>*>& channels, std::string& error) {
    if (channels.empty() || channels.size() > 2 || channels[0]->empty()) {
        error = path + ": nothing to write";
        return false;
    }
    if (!protect.empty() && same_file(path, protect)) {
        error = path + ": that is the lead's own file; it is never written";
        return false;
    }
    std::error_code ec;
    fs::remove(path, ec);  // an old render of ours; the lead was excluded above
    WavWriter w;
    if (!w.open(path, static_cast<std::uint32_t>(sample_rate + 0.5), static_cast<std::uint16_t>(channels.size()),
                WavWriter::Format::Float32, 0)) {
        error = path + ": cannot create the file";
        return false;
    }
    const std::size_t frames = channels[0]->size();
    const std::size_t nch = channels.size();
    constexpr std::size_t kBlock = 16384;
    std::vector<float> buf(kBlock * nch);
    for (std::size_t pos = 0; pos < frames; pos += kBlock) {
        const std::size_t n = std::min(kBlock, frames - pos);
        for (std::size_t i = 0; i < n; ++i)
            for (std::size_t c = 0; c < nch; ++c) buf[i * nch + c] = (*channels[c])[pos + i];
        if (!w.write(buf.data(), n)) {
            error = path + ": write error";
            return false;
        }
    }
    if (!w.close()) {
        error = path + ": cannot finish the file";
        return false;
    }
    return true;
}

}  // namespace sonora::analyze::vocalglue
