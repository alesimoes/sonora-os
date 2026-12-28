// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/drumkit/hit_import.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <utility>

#include "sonora/audio_file_reader.h"
#include "sonora/audio_import.h"
#include "sonora/dsp/drum_anchor.h"
#include "sonora/dsp/math.h"

namespace sonora::drumkit {

namespace {

// One hit, not a track: a longer file is a mistake worth saying.
constexpr double kMaxFileSeconds = 10.0;
constexpr float kSilence = 1e-3f;            // -60 dBFS
constexpr std::size_t kFadeInFrames = 24;    // 0.5 ms, only where a lead was cut
constexpr std::size_t kFadeOutFrames = 480;  // 10 ms, only where a tail was cut

struct Loaded {
    std::vector<float> audio;  // interleaved, at kKitRate
    std::uint32_t channels = 1;
};

bool refuse(std::string& why, const char* text) {
    why = text;
    return false;
}

bool load(const std::string& path, Loaded& out, HitImportReport& report, std::string& why) {
    AudioFileReader reader;
    if (!reader.open(path, why)) return false;
    const std::uint32_t rate = reader.sample_rate();
    const std::int64_t frames = reader.frames();
    out.channels = reader.channels();
    report.source_channels = out.channels;
    report.source_rate = rate;
    if (out.channels < 1 || out.channels > kMaxChannels) return refuse(why, "it is neither mono nor stereo");
    if (rate < 8000 || rate > 384000) return refuse(why, "its sample rate is not one we read");
    if (frames <= 0) return refuse(why, "it is empty");
    if (static_cast<double>(frames) > kMaxFileSeconds * rate) {
        return refuse(why, "it is longer than 10 seconds: choose a file with one hit in it");
    }
    std::vector<float> raw(static_cast<std::size_t>(frames) * out.channels);
    if (reader.read(0, frames, raw.data()) != frames) return refuse(why, "it cannot be read to its end");
    if (!std::all_of(raw.begin(), raw.end(), [](float v) { return std::isfinite(v); })) {
        return refuse(why, "its audio is damaged");
    }
    if (rate == kKitRate) {
        out.audio = std::move(raw);
        return true;
    }
    Resampler rs(rate, kKitRate, static_cast<std::uint16_t>(out.channels));
    rs.push(raw.data(), static_cast<std::size_t>(frames), out.audio);
    rs.finish(frames, out.audio);
    report.resampled = true;
    return true;
}

float peak_of(const std::vector<float>& x) {
    float peak = 0.0f;
    for (float v : x) peak = std::max(peak, std::fabs(v));
    return peak;
}

// The two channels as one, for the anchor alone. A hit whose sides cancel is
// placed by its left side.
std::vector<float> to_mono(const Loaded& in) {
    const std::size_t frames = in.audio.size() / in.channels;
    std::vector<float> mono(frames);
    for (std::size_t i = 0; i < frames; ++i) {
        const float l = in.audio[i * in.channels];
        mono[i] = in.channels == 2 ? 0.5f * (l + in.audio[i * 2 + 1]) : l;
    }
    if (in.channels == 2 && peak_of(mono) < 0.1f * peak_of(in.audio)) {
        for (std::size_t i = 0; i < frames; ++i) mono[i] = in.audio[i * 2];
    }
    return mono;
}

float raised_cosine(std::size_t i, std::size_t n) {
    return static_cast<float>(0.5 - 0.5 * std::cos(dsp::kPi * (static_cast<double>(i) + 0.5) / static_cast<double>(n)));
}

// Cuts what the kit cannot hold, and fades only where it cut.
void trim(Loaded& hit, double anchor, Sample& s, HitImportReport& report) {
    const std::size_t ch = hit.channels;
    std::size_t frames = hit.audio.size() / ch;
    const double lead = static_cast<double>(kMaxLeadFrames);
    const std::size_t start = anchor > lead ? static_cast<std::size_t>(std::ceil(anchor - lead)) : 0;
    if (start > 0) {
        hit.audio.erase(hit.audio.begin(), hit.audio.begin() + static_cast<std::ptrdiff_t>(start * ch));
        frames -= start;
        const std::size_t n = std::min(kFadeInFrames, frames);
        for (std::size_t i = 0; i < n * ch; ++i) hit.audio[i] *= raised_cosine(i / ch, n);
        report.lead_cut_ms = 1000.0 * static_cast<double>(start) / kKitRate;
    }
    if (frames > kMaxSampleFrames) {
        report.tail_cut_ms = 1000.0 * static_cast<double>(frames - kMaxSampleFrames) / kKitRate;
        frames = kMaxSampleFrames;
        hit.audio.resize(frames * ch);
        for (std::size_t i = 0; i < kFadeOutFrames; ++i) {
            for (std::size_t c = 0; c < ch; ++c) hit.audio[(frames - 1 - i) * ch + c] *= raised_cosine(i, kFadeOutFrames);
        }
    }
    s.anchor_frame = static_cast<float>(std::max(0.0, anchor - static_cast<double>(start)));
}

bool import_one(const HitFile& file, Loaded& hit, Sample& s, HitImportReport& report, std::string& why) {
    report.path = file.path;
    if (!load(file.path, hit, report, why)) return false;
    if (peak_of(hit.audio) < kSilence) return refuse(why, "it is silent");
    const std::vector<float> mono = to_mono(hit);
    std::vector<float> scratch(mono.size());
    const dsp::DrumAnchor a = dsp::find_hit_anchor(mono.data(), mono.size(), kKitRate, scratch.data());
    if (!a.found) return refuse(why, "no hit was found in it");
    trim(hit, a.frame, s, report);
    s.drum = file.drum;
    s.level_db = static_cast<float>(dsp::gain_to_db(peak_of(hit.audio), -120.0));
    return true;
}

void widen(std::vector<float>& audio) {
    std::vector<float> both(audio.size() * 2);
    for (std::size_t k = 0; k < audio.size(); ++k) both[2 * k] = both[2 * k + 1] = audio[k];
    audio = std::move(both);
}

}  // namespace

bool import_hits(const std::string& name, const std::string& source_note, const std::vector<HitFile>& files,
                 DrumKit& kit, std::vector<HitImportReport>& reports, std::string& error) {
    if (files.size() > 2 * std::size_t{kMaxRoundRobins}) return refuse(error, "too many hits for one kit");
    DrumKit out;
    out.name = name;
    out.source_note = source_note;
    std::vector<HitImportReport> notes;
    std::vector<std::uint32_t> widths;
    std::uint32_t takes[2] = {0, 0};
    for (const HitFile& f : files) {
        Loaded hit;
        Sample s;
        HitImportReport r;
        std::string why;
        if (!import_one(f, hit, s, r, why)) {
            // The reader's own sentences already name the file.
            error = why.compare(0, f.path.size(), f.path) == 0 ? why : f.path + ": " + why;
            return false;
        }
        s.round_robin = takes[static_cast<std::size_t>(f.drum)]++;
        s.audio = std::move(hit.audio);
        out.channels = std::max(out.channels, hit.channels);
        widths.push_back(hit.channels);
        out.samples.push_back(std::move(s));
        notes.push_back(std::move(r));
    }
    for (std::size_t i = 0; i < out.samples.size(); ++i) {
        if (widths[i] != out.channels) widen(out.samples[i].audio);
    }
    if (!check_kit(out, error)) return false;
    kit = std::move(out);
    reports = std::move(notes);
    return true;
}

}  // namespace sonora::drumkit
