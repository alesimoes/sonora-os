// SPDX-License-Identifier: GPL-3.0-or-later
//
// What the loop preview's worker does before the voice starts (ADR-0260 §4,
// ADR-0275): decode the file, convert it to the session rate, and stretch
// only the loop's own length to the tempo ratio through the time.elastic
// stretcher. Results are cached by (decoded content hash, ratio), so
// auditioning the same loop twice stretches it once. Never the audio thread:
// everything here allocates and reads files.
#pragma once

#include <atomic>
#include <cstdint>
#include <deque>
#include <memory>
#include <string>

#include "sonora/elastic/elastic_job.h"
#include "sonora/stretch/stretcher.h"

namespace sonora::loop_preview {

// A ratio within half a percent of unity plays the loop as it is: nobody
// hears that difference and the stretcher would only colour the sound.
inline constexpr std::uint32_t kUnityTolerance = 5000;  // millionths
// Past this the loop is resampled (Varispeed) rather than stretched
// (Rhythmic), so a long file does not hold the worker for seconds.
inline constexpr std::uint32_t kRhythmicMaxSeconds = 30;

bool needs_stretch(std::uint32_t ratio_micro);
// Frames the loop lasts once played at `ratio_micro`.
std::int64_t stretched_frames(std::int64_t frames, std::uint32_t ratio_micro);
stretch::Algorithm algorithm_for(std::int64_t frames, std::uint32_t sample_rate);

// Header only. False, with the contract's refusal, for a file that does not
// decode or that lasts more than `max_seconds` at `session_rate` once played
// at `ratio_micro`.
bool probe_loop(const std::string& path, std::uint32_t session_rate, std::uint32_t ratio_micro,
                std::uint32_t max_seconds, std::string& why);

class PreviewRenderer {
public:
    // An empty `stretcher` falls back to stretch::LinearResampleStretcher,
    // so a build without the library still auditions at the session tempo.
    PreviewRenderer(std::uint32_t session_rate, elastic::StretcherFactory stretcher);

    // Stereo [2][frames] at the session rate. False, with the reason, on a
    // read or stretch failure or once `cancel` is set.
    bool render(const std::string& path, std::uint32_t ratio_micro,
                const std::atomic<bool>& cancel,
                std::shared_ptr<const stretch::Planar>& out, std::string& why);

    // How many renders ran the stretcher, for the tests.
    std::uint64_t stretches() const { return stretches_; }

private:
    struct Entry {
        std::uint64_t hash = 0;
        std::uint32_t ratio = 0;
        std::shared_ptr<const stretch::Planar> audio;
    };
    bool decode(const std::string& path, const std::atomic<bool>& cancel,
                stretch::Planar& out, std::string& why) const;
    bool stretch(const stretch::Planar& in, std::uint32_t ratio_micro,
                 const std::atomic<bool>& cancel, stretch::Planar& out, std::string& why);

    std::uint32_t rate_;
    elastic::StretcherFactory stretcher_;
    std::deque<Entry> cache_;
    std::uint64_t stretches_ = 0;
};

}  // namespace sonora::loop_preview
