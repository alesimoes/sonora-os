// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/audio_file_reader.h"

#include <cctype>
#include <cstdio>
#include <cstring>

#include "mp3_reader.h"
#include "sonora/wav_reader.h"

namespace sonora {

namespace {

bool riff_like(const unsigned char* h, std::size_t n) {
    return n >= 4 && (std::memcmp(h, "RIFF", 4) == 0 || std::memcmp(h, "RF64", 4) == 0 ||
                      std::memcmp(h, "BW64", 4) == 0);
}

}  // namespace

AudioFileReader::AudioFileReader() = default;
AudioFileReader::~AudioFileReader() = default;

void AudioFileReader::close() {
    wav_.reset();
    mp3_.reset();
    kind_ = Kind::None;
}

bool AudioFileReader::open(const std::string& path, std::string& error) {
    close();
    unsigned char head[12] = {};
    std::size_t n = 0;
    if (std::FILE* f = std::fopen(path.c_str(), "rb")) {
        n = std::fread(head, 1, sizeof head, f);
        std::fclose(f);
    } else {
        error = "cannot open " + path;
        return false;
    }
    if (riff_like(head, n)) {
        wav_ = std::make_unique<WavReader>();
        if (!wav_->open(path, error)) {
            wav_.reset();
            return false;
        }
        kind_ = Kind::Wav;
        return true;
    }
    // Anything else is tried as MP3: a file with a few bytes of junk before
    // its first frame does not sniff as one but still decodes.
    mp3_ = std::make_unique<Mp3Reader>();
    std::string mp3_error;
    if (!mp3_->open(path, mp3_error)) {
        mp3_.reset();
        error = Mp3Reader::sniff(head, n) ? mp3_error : "not a WAV, BWF or MP3 file";
        return false;
    }
    kind_ = Kind::Mp3;
    return true;
}

uint16_t AudioFileReader::channels() const {
    return wav_ ? wav_->channels() : mp3_ ? mp3_->channels() : 0;
}

uint32_t AudioFileReader::sample_rate() const {
    return wav_ ? wav_->sample_rate() : mp3_ ? mp3_->sample_rate() : 0;
}

int64_t AudioFileReader::frames() const {
    return wav_ ? wav_->frames() : mp3_ ? mp3_->frames() : 0;
}

bool AudioFileReader::floating() const {
    if (mp3_) return true;
    return wav_ && wav_->encoding() == WavReader::Encoding::Float32;
}

uint64_t AudioFileReader::time_reference() const { return wav_ ? wav_->time_reference() : 0; }

int64_t AudioFileReader::read(int64_t start, int64_t count, float* interleaved) {
    if (wav_) return wav_->read(start, count, interleaved);
    if (mp3_) return mp3_->read(start, count, interleaved);
    return -1;
}

bool readable_audio_extension(const std::string& ext) {
    std::string e;
    for (const char c : ext) e.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
    return e == "wav" || e == "wave" || e == "bwf" || e == "rf64" || e == "mp3";
}

}  // namespace sonora
