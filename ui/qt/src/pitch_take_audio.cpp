// SPDX-License-Identifier: GPL-3.0-or-later
#include "pitch_take_audio.h"

#include "sonora/wav_reader.h"

namespace sonora::ui {

bool tunable_channels(const std::vector<::sonora::model::SourceRef>& channels,
                      const std::string& region_name, std::string& why) {
    for (std::size_t c = 0; c < channels.size(); ++c) {
        if (channels[c].source != channels[0].source || channels[c].channel != c) {
            why = "Region \"" + region_name +
                  "\" plays more than one file or not its file's channels in order; "
                  "consolidate it before tuning";
            return false;
        }
    }
    return !channels.empty();
}

bool read_take_mono(const std::string& wav, uint64_t start, uint64_t length,
                    std::size_t region_channels, std::vector<float>& mono, uint32_t& rate,
                    std::string& why) {
    WavReader reader;
    if (!reader.open(wav, why)) return false;
    const std::size_t in_file = reader.channels();
    if (region_channels == 0 || in_file < region_channels) {
        why = "The region's audio file has fewer channels than the region";
        return false;
    }
    if (length == 0 || start + length > static_cast<uint64_t>(reader.frames())) {
        why = "The region's audio file is shorter than the region";
        return false;
    }
    const auto frames = static_cast<int64_t>(length);
    std::vector<float> inter(static_cast<std::size_t>(length) * in_file);
    if (reader.read(static_cast<int64_t>(start), frames, inter.data()) != frames) {
        why = "Could not read the region's audio file";
        return false;
    }
    mono.assign(static_cast<std::size_t>(length), 0.0f);
    for (std::size_t f = 0; f < mono.size(); ++f) {
        float sum = 0.0f;
        for (std::size_t c = 0; c < region_channels; ++c) sum += inter[f * in_file + c];
        mono[f] = sum / float(region_channels);
    }
    rate = reader.sample_rate();
    return true;
}

}  // namespace sonora::ui
