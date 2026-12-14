// SPDX-License-Identifier: GPL-3.0-or-later
#include "mp3_reader.h"

#include <cstdio>
#include <cstring>

#include "minimp3_config.h"

namespace sonora {

struct Mp3Decoder {
    mp3dec_ex_t ex{};
    bool opened = false;
    ~Mp3Decoder() {
        if (opened) mp3dec_ex_close(&ex);
    }
};

namespace {

// An MP3 past this is not a song or a guide; refusing it keeps a mislabelled
// disk image from being read into memory.
constexpr long long kMaxBytes = 1LL << 30;

bool slurp(const std::string& path, std::vector<unsigned char>& out, std::string& error) {
    std::FILE* f = std::fopen(path.c_str(), "rb");
    if (f == nullptr) {
        error = "cannot open " + path;
        return false;
    }
    out.clear();
    unsigned char chunk[65536];
    for (;;) {
        const std::size_t n = std::fread(chunk, 1, sizeof chunk, f);
        out.insert(out.end(), chunk, chunk + n);
        if (static_cast<long long>(out.size()) > kMaxBytes) {
            std::fclose(f);
            error = "the file is larger than 1 GiB; it is not an MP3 Sonora imports";
            return false;
        }
        if (n < sizeof chunk) break;
    }
    const bool bad = std::ferror(f) != 0;
    std::fclose(f);
    if (bad) {
        error = "read error in " + path;
        return false;
    }
    return true;
}

int samples_per_frame(const mp3dec_frame_info_t& info) {
    if (info.layer == 1) return 384;
    if (info.layer == 2) return 1152;
    return info.hz >= 32000 ? 1152 : 576;  // Layer III: MPEG-2 and 2.5 halve it
}

struct FrameCount {
    uint64_t samples = 0;  // channels included, as minimp3 counts them
};

int count_frame(void* user, const uint8_t*, int, int, size_t, uint64_t, mp3dec_frame_info_t* info) {
    auto* c = static_cast<FrameCount*>(user);
    c->samples += static_cast<uint64_t>(samples_per_frame(*info)) * static_cast<uint64_t>(info->channels);
    return 0;
}

}  // namespace

Mp3Reader::Mp3Reader() = default;
Mp3Reader::~Mp3Reader() = default;

bool Mp3Reader::sniff(const unsigned char* head, std::size_t n) {
    if (n >= 3 && std::memcmp(head, "ID3", 3) == 0) return true;
    return n >= 2 && head[0] == 0xFF && (head[1] & 0xE0) == 0xE0;
}

void Mp3Reader::close() {
    dec_.reset();
    bytes_.clear();
    bytes_.shrink_to_fit();
    channels_ = 0;
    sample_rate_ = 0;
    frames_ = 0;
    cursor_ = 0;
    gapless_ = false;
}

bool Mp3Reader::open(const std::string& path, std::string& error) {
    close();
    if (!slurp(path, bytes_, error)) {
        close();
        return false;
    }
    // A run of valid frame headers, not one lucky sync word: random bytes
    // must not be taken for audio.
    if (bytes_.empty() || mp3dec_detect_buf(bytes_.data(), bytes_.size()) != 0) {
        close();
        error = "not an MP3 file (no run of MPEG audio frames)";
        return false;
    }
    dec_ = std::make_unique<Mp3Decoder>();
    if (mp3dec_ex_open_buf(&dec_->ex, bytes_.data(), bytes_.size(), MP3D_SEEK_TO_SAMPLE) != 0) {
        close();
        error = "the MP3 cannot be decoded";
        return false;
    }
    dec_->opened = true;
    const mp3dec_ex_t& ex = dec_->ex;
    if (ex.info.channels < 1 || ex.info.channels > 2 || ex.info.hz <= 0 || ex.samples == 0) {
        close();
        error = "the MP3 holds no audio";
        return false;
    }
    channels_ = static_cast<uint16_t>(ex.info.channels);
    sample_rate_ = static_cast<uint32_t>(ex.info.hz);
    frames_ = static_cast<int64_t>(ex.samples / channels_);
    gapless_ = ex.vbr_tag_found != 0;
    if (gapless_) {
        // The tag says how many frames the encoder wrote; a file cut short
        // (an interrupted download) has fewer, and would import short and
        // silently. The tag frame itself is counted too, hence the slack.
        FrameCount c;
        mp3dec_iterate_buf(bytes_.data(), bytes_.size(), count_frame, &c);
        const uint64_t need = ex.detected_samples + static_cast<uint64_t>(ex.start_delay);
        if (c.samples < need) {
            close();
            error = "the MP3 is truncated: its header promises more audio than the file holds";
            return false;
        }
    }
    cursor_ = 0;
    return true;
}

int64_t Mp3Reader::read(int64_t start, int64_t count, float* interleaved) {
    if (!dec_ || start < 0 || count < 0) return -1;
    if (start >= frames_ || count == 0) return 0;
    mp3dec_ex_t& ex = dec_->ex;
    if (start != cursor_) {
        if (mp3dec_ex_seek(&ex, static_cast<uint64_t>(start) * channels_) != 0) return -1;
        cursor_ = start;
    }
    if (count > frames_ - start) count = frames_ - start;
    ex.last_error = 0;
    const size_t got = mp3dec_ex_read(&ex, interleaved, static_cast<size_t>(count) * channels_);
    if (got == 0 && ex.last_error != 0) return -1;
    const int64_t n = static_cast<int64_t>(got / channels_);
    cursor_ += n;
    return n;
}

}  // namespace sonora
