// SPDX-License-Identifier: GPL-3.0-or-later
//
// The one decoding seam for audio the operator brings in from outside the
// session (ADR-0378): a WAV/BWF/RF64 file goes to WavReader, an MP3 file to
// the vendored minimp3 decoder. Which one is decided by the bytes, never by
// the name, so a mislabelled file still opens or fails with a reason.
//
// Offline only: decoding allocates. Session takes stay BWF and the playback
// disk reader keeps reading them with WavReader; nothing on the audio thread
// goes through here.
#pragma once

#include <cstdint>
#include <memory>
#include <string>

namespace sonora {

class WavReader;
class Mp3Reader;

class AudioFileReader {
public:
    enum class Kind { None, Wav, Mp3 };

    AudioFileReader();
    ~AudioFileReader();

    AudioFileReader(const AudioFileReader&) = delete;
    AudioFileReader& operator=(const AudioFileReader&) = delete;

    // On failure `error` says what is wrong with the file (not WAV or MP3,
    // truncated, no audio), and the reader is closed.
    bool open(const std::string& path, std::string& error);
    void close();

    bool is_open() const { return kind_ != Kind::None; }
    Kind kind() const { return kind_; }
    uint16_t channels() const;
    uint32_t sample_rate() const;
    // For an MP3 with a LAME/Xing tag, the length without the encoder delay
    // and padding, so the decode lines up with the source it was made from.
    int64_t frames() const;
    // True for 32-bit float WAV and for MP3, whose decoder output is float
    // and may pass full scale; a copy keeps those overs as float.
    bool floating() const;
    // BWF TimeReference; 0 for a plain WAV and for MP3.
    uint64_t time_reference() const;

    // Up to `count` interleaved frames from frame `start`, as float. Short at
    // the end of the audio, -1 on a read or decode error. Sequential reads
    // are cheapest; an MP3 seek is sample-accurate but decodes from the
    // nearest frame before it.
    int64_t read(int64_t start, int64_t count, float* interleaved);

private:
    Kind kind_ = Kind::None;
    std::unique_ptr<WavReader> wav_;
    std::unique_ptr<Mp3Reader> mp3_;
};

// Whether a file name's extension (any case, without the dot) is one the
// pickers offer to AudioFileReader: wav, wave, bwf, rf64, mp3. Only a hint
// for listing; open() still decides by the bytes.
bool readable_audio_extension(const std::string& ext);

}  // namespace sonora
