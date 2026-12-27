// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/native/tonaltrim_reference.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <new>
#include <system_error>

#include "sonora/audio_file_reader.h"
#include "sonora/native/tonaltrim.h"
#include "sonora/tonaltrim/match_engine.h"
#include "sonora/tonaltrim/match_roles.h"

namespace sonora::native {

const char kTonalTrimReferenceExtensions[] = "wav,wave,bwf,rf64,mp3";

namespace {

// The header is the file's own claim: checked before anything is sized from it.
constexpr std::uint32_t kMinRate = 8000, kMaxRate = 384000, kMaxChannels = 8;
// The engine designs nothing from under 8 s of signal (kMatchLearnMinSeconds):
// less is the riff being played, not the instrument.
constexpr double kMinSeconds = 10.0;
constexpr double kMaxMeasuredSeconds = 120.0;
constexpr std::int64_t kStretches = 12;
constexpr std::int64_t kChunk = 4096;
// A stretch cut out of a longer recording fades in and out over this many
// frames, so the cut itself is not measured as a click.
constexpr std::int64_t kFade = 1024;
// The engine's background job advances once per convolver block; none lasts
// this many blocks.
constexpr std::uint32_t kMaxFlushBlocks = 8192;
constexpr double kEdgeGap = 0.0036;  // half a point of a 1/96 octave grid

// The state path is untrusted (the same floor as the cabinet's reader,
// cab_file.cpp): bounded, no NUL, no URL, no "..", and a regular file that is
// not a link, so a FIFO or a device cannot block the loading thread.
bool path_is_acceptable(const std::string& path, std::string& error) {
    if (path.empty() || path.size() > 4096 || path.find('\0') != std::string::npos) {
        error = "the file path is empty, too long or contains a NUL";
        return false;
    }
    if (path.find("://") != std::string::npos) {
        error = "a URL is not a file path";
        return false;
    }
    const std::filesystem::path p(path);
    for (const auto& part : p)
        if (part == "..") {
            error = "the file path may not contain '..'";
            return false;
        }
    std::error_code ec;
    const auto st = std::filesystem::symlink_status(p, ec);
    if (ec || !std::filesystem::is_regular_file(st)) {
        error = "not a regular file (missing, a link, a directory, a pipe or a device)";
        return false;
    }
    return true;
}

// The recording is measured twice: on the guitar grid, whose points are the
// ones this reader always gave, and over the whole audible band for the roles
// that reach further (match_roles.h).
struct Listeners {
    tonaltrim::MatchEngine band, wide;
};

// Feeds `count` mono frames to the engine; its output is not wanted.
void feed(tonaltrim::MatchEngine& engine, const float* mono, float* scratch, std::uint32_t count) {
    const float* in[1] = {mono};
    float* out[1] = {scratch};
    engine.process(in, out, count);
}

void feed(Listeners& l, const float* mono, float* scratch, std::uint32_t count) {
    feed(l.band, mono, scratch, count);
    feed(l.wide, mono, scratch, count);
}

// The band's points as they are, and beyond its edges the wide measurement at
// the band's level: the mean difference over what both have.
void join(const Listeners& l, std::vector<double>& hz, std::vector<double>& db) {
    const auto &bh = l.band.grid_hz(), &bd = l.band.measured_db(), &wh = l.wide.grid_hz(), &wd = l.wide.measured_db();
    double sum = 0.0;
    std::size_t common = 0, at = 0;
    for (std::size_t i = 0; i < wh.size(); ++i) {
        if (wh[i] < bh.front() || wh[i] > bh.back()) continue;
        while (at + 1 < bh.size() && bh[at + 1] <= wh[i]) ++at;
        sum += bd[at] - wd[i];
        ++common;
    }
    const double level = common != 0 ? sum / static_cast<double>(common) : 0.0;
    // Not closer to the edge than half a point: the frequencies must rise.
    const double low = bh.front() * (1.0 - kEdgeGap), high = bh.back() * (1.0 + kEdgeGap);
    hz.clear();
    db.clear();
    for (std::size_t i = 0; i < wh.size() && wh[i] < low; ++i) {
        hz.push_back(wh[i]);
        db.push_back(wd[i] + level);
    }
    hz.insert(hz.end(), bh.begin(), bh.end());
    db.insert(db.end(), bd.begin(), bd.end());
    for (std::size_t i = 0; i < wh.size(); ++i) {
        if (wh[i] <= high) continue;
        hz.push_back(wh[i]);
        db.push_back(wd[i] + level);
    }
}

}  // namespace

bool read_tonaltrim_reference(const std::string& path, std::vector<double>& hz, std::vector<double>& db,
                              std::string& error) {
    try {
        if (!path_is_acceptable(path, error)) return false;
        sonora::AudioFileReader reader;
        if (!reader.open(path, error)) return false;
        const std::int64_t frames = reader.frames();
        const std::uint32_t rate = reader.sample_rate();
        const std::uint32_t ch = reader.channels();
        if (ch == 0 || ch > kMaxChannels || rate < kMinRate || rate > kMaxRate) {
            error = "an unusable header (channels or sample rate)";
            return false;
        }
        if (frames < static_cast<std::int64_t>(kMinSeconds * rate)) {
            error = "shorter than 10 s: too little to tell a timbre from the notes played";
            return false;
        }
        Listeners engine;
        const auto wide = tonaltrim::fitted_to_rate(tonaltrim::match_role_spec(tonaltrim::MatchRole::Mix), rate);
        if (!engine.band.prepare(static_cast<double>(rate), 1, tonaltrim::kGuitarMatchGrid) ||
            !engine.wide.prepare(static_cast<double>(rate), 1, wide)) {
            error = "its sample rate is not one the match can measure";
            return false;
        }
        const auto cap = static_cast<std::int64_t>(kMaxMeasuredSeconds * rate);
        const bool whole = frames <= cap;
        const std::int64_t stretches = whole ? 1 : kStretches;
        const std::int64_t length = whole ? frames : cap / kStretches;
        std::vector<float> interleaved(static_cast<std::size_t>(kChunk) * ch);
        std::vector<float> mono(static_cast<std::size_t>(kChunk)), scratch(static_cast<std::size_t>(kChunk));
        for (std::int64_t s = 0; s < stretches; ++s) {
            const std::int64_t start = whole ? 0 : (frames - length) * s / (kStretches - 1);
            for (std::int64_t at = 0; at < length; at += kChunk) {
                const std::int64_t want = std::min(kChunk, length - at);
                const std::int64_t got = reader.read(start + at, want, interleaved.data());
                if (got < 0) {
                    error = "the recording could not be decoded to its end";
                    return false;
                }
                for (std::int64_t i = 0; i < got; ++i) {
                    double sum = 0.0;
                    for (std::uint32_t c = 0; c < ch; ++c) {
                        const float x = interleaved[static_cast<std::size_t>(i) * ch + c];
                        if (std::isfinite(x)) sum += x;
                    }
                    double gain = 1.0;
                    if (!whole) {
                        const std::int64_t edge = std::min(at + i, length - 1 - (at + i));
                        if (edge < kFade) gain = static_cast<double>(edge) / static_cast<double>(kFade);
                    }
                    mono[static_cast<std::size_t>(i)] = static_cast<float>(gain * sum / ch);
                }
                if (got > 0) feed(engine, mono.data(), scratch.data(), static_cast<std::uint32_t>(got));
                if (got < want) break;  // the header promised more than the file holds: what was read counts
            }
        }
        // The measurement is finished by a background job spread over the
        // blocks that follow: silence is fed (it is not learned from) until
        // no job is half done.
        std::fill(mono.begin(), mono.end(), 0.0f);
        const std::uint32_t block = std::min(engine.band.geometry().partition, static_cast<std::uint32_t>(kChunk));
        feed(engine, mono.data(), scratch.data(), block);
        for (std::uint32_t i = 0; i < kMaxFlushBlocks && !(engine.band.idle() && engine.wide.idle()); ++i)
            feed(engine, mono.data(), scratch.data(), block);
        if (engine.band.learned_frames() == 0 || !engine.band.idle() || !engine.wide.idle()) {
            error = "too quiet, or fewer than 8 s of it are above its own noise";
            return false;
        }
        join(engine, hz, db);
        for (const double v : db)
            if (!std::isfinite(v)) {
                error = "its spectrum could not be measured";
                return false;
            }
        return true;
    } catch (const std::bad_alloc&) {
        error = "out of memory reading the recording";
        return false;
    }
}

std::unique_ptr<Processor> make_tonaltrim_plugin() {
    return make_tonaltrim_with_reference(&read_tonaltrim_reference, kTonalTrimReferenceExtensions);
}

}  // namespace sonora::native
