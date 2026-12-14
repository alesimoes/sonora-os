// SPDX-License-Identifier: GPL-3.0-or-later
//
// MPEG audio (MP3) decoding over the vendored minimp3 (CC0, ADR-0378).
// Private to common/audiofile: consumers open files through AudioFileReader.
#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace sonora {

struct Mp3Decoder;  // wraps minimp3's mp3dec_ex_t, kept out of this header

class Mp3Reader {
public:
    Mp3Reader();
    ~Mp3Reader();

    Mp3Reader(const Mp3Reader&) = delete;
    Mp3Reader& operator=(const Mp3Reader&) = delete;

    // Whether `head` (the first bytes of a file) starts like MPEG audio: an
    // ID3v2 tag or a frame sync. A cheap sniff; open() is the real test.
    static bool sniff(const unsigned char* head, std::size_t n);

    bool open(const std::string& path, std::string& error);
    void close();

    uint16_t channels() const { return channels_; }
    uint32_t sample_rate() const { return sample_rate_; }
    int64_t frames() const { return frames_; }
    // Whether a LAME/Xing tag gave the encoder delay and padding.
    bool gapless() const { return gapless_; }

    int64_t read(int64_t start, int64_t count, float* interleaved);

private:
    std::vector<unsigned char> bytes_;  // the decoder reads from here
    std::unique_ptr<Mp3Decoder> dec_;
    uint16_t channels_ = 0;
    uint32_t sample_rate_ = 0;
    int64_t frames_ = 0;
    int64_t cursor_ = 0;  // the frame the decoder will produce next
    bool gapless_ = false;
};

}  // namespace sonora
