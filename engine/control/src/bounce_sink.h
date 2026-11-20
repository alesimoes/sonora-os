// SPDX-License-Identifier: GPL-3.0-or-later
// The file a bounce writes, shared by the offline and real-time modes.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "sonora/api/bounce.h"
#include "sonora/audio_export.h"
#include "sonora/bounce.h"
#include "sonora/dsp/loudness.h"
#include "sonora/wav_writer.h"

namespace sonora::bounce_detail {

// The file being written: stereo, measured as it goes.
class Sink {
public:
    // The mix is rendered to a float32 file next to the one that is kept
    // (`<name>.render`), then converted to the chosen file in finish(): the
    // loudness is known only at the end, and so is the gain it needs.
    bool open(const std::string& session_dir, const std::string& stem, uint32_t rate,
              const api::BounceOptions& opts, uint64_t start, const std::string& description,
              std::string& error);
    bool add(const float* l, const float* r, std::size_t n, std::string& error);
    void abandon();
    // Synced and closed; normalised when asked. Fills `out`.
    bool finish(const api::BounceOptions& opts, BounceResult& out, std::string& error);

    uint64_t frames() const { return frames_; }
    std::string path() const { return dir_ + "/" + file_; }

private:
    std::string render_path() const { return path() + ".render"; }

    WavWriter writer_;
    ExportSpec spec_;
    dsp::LoudnessMeter meter_;
    std::vector<float> buf_;
    std::string dir_, file_, description_;
    uint32_t rate_ = 48000;
    uint64_t start_ = 0;
    uint64_t frames_ = 0;
    float peak_ = 0.0f;
    bool nonfinite_ = false;
};

}  // namespace sonora::bounce_detail
