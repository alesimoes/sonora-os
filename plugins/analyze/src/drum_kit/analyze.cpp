// SPDX-License-Identifier: GPL-3.0-or-later
#include "analyze.h"

#include <algorithm>
#include <cmath>
#include <filesystem>

#include "cut.h"
#include "detect.h"
#include "score.h"
#include "sonora/analyze/separation.h"

namespace sonora::analyze::drumkit_extract {
namespace {

using drumkit::Drum;
using drumkit::Hit;
using drumkit::HitDoc;
using drumkit::HitState;
using drumkit::SourceKind;

constexpr std::size_t kSuggestions = 8;
constexpr std::size_t kCompositeFrom = 4, kCompositeMost = 64;

struct Signals {
    Audio source, stem, kick, snare;
    bool separated = false, split = false;
    const Audio& cut_from(Drum d) const {
        if (split) return d == Drum::Kick ? kick : snare;
        return separated ? stem : source;
    }
};

bool cancelled(const AnalyzeRequest& r, std::string& error) {
    if (!r.cancel || !r.cancel->load()) return false;
    error = "cancelled";
    return true;
}

void say(const AnalyzeRequest& r, const char* phase) {
    if (r.progress) r.progress(phase);
}

// The drum stem (model) and its pieces, written where `build` will find them.
bool prepare_signals(const AnalyzeRequest& r, Signals& s, drumkit::SeparationUsed& used, std::string& error) {
    const bool separate = r.separator && r.kind == SourceKind::Mix;
    const bool split = r.pieces && (separate || r.kind == SourceKind::Drums);
    if (!separate && !split) return true;
    std::error_code ec;
    std::filesystem::create_directories(r.work_dir, ec);
    const std::string stem_path = (std::filesystem::path(r.work_dir) / "drums.wav").string();
    say(r, "separating");
    bool nc = false;
    if (separate) {
        SeparationOutput out;
        if (!run_separation(*r.separator, s.source, r.cancel, out, error) || !take_stem(out, "drums", s.stem, error))
            return false;
        used.model = r.separator->model_name();
        nc = r.separator->non_commercial();
    } else {
        s.stem = s.source;
    }
    s.separated = true;
    if (!write_audio(stem_path, s.stem.rate, s.stem.channels, s.stem.interleaved, error)) return false;
    if (split) {
        if (!r.pieces->split(s.stem, s.kick, s.snare, r.cancel, error)) return false;
        if (!write_audio(piece_path(stem_path, Drum::Kick), s.kick.rate, s.kick.channels, s.kick.interleaved, error) ||
            !write_audio(piece_path(stem_path, Drum::Snare), s.snare.rate, s.snare.channels, s.snare.interleaved,
                         error))
            return false;
        s.split = true;
        if (!used.model.empty()) used.model += " + ";
        used.model += r.pieces->model_name();
        nc = nc || r.pieces->non_commercial();
    }
    used.used = true;
    used.stem_path = stem_path;
    used.licence_label = nc ? kNcModelLabel : "";
    return true;
}

std::vector<Found> hits_of(const AnalyzeRequest& r, const Signals& s, Drum drum) {
    const SourceKind own = drum == Drum::Kick ? SourceKind::Kick : SourceKind::Snare;
    const bool one_drum = r.kind == SourceKind::Kick || r.kind == SourceKind::Snare;
    if (one_drum && r.kind != own) return {};
    auto all = detect_hits(s.cut_from(drum).mono, s.split ? own : r.kind, r.cancel);
    const std::size_t lo = static_cast<std::size_t>(r.start_s * 48000.0);
    const std::size_t hi = r.end_s > 0.0 ? static_cast<std::size_t>(r.end_s * 48000.0) : s.source.mono.size();
    all.erase(std::remove_if(all.begin(), all.end(),
                             [&](const Found& f) { return f.drum != drum || f.onset < lo || f.onset >= hi; }),
              all.end());
    return all;
}

Hit make_hit(const Audio& signal, const Found& f, const Measured& m, const Score& score) {
    const double to_source = double(signal.rate) / 48000.0;
    const std::size_t end = std::min(f.next > f.onset + 240 ? f.next - 240 : f.next, f.onset + drumkit::kMaxSampleFrames);
    Hit h;
    h.drum = f.drum;
    h.onset_frame = std::llround(double(f.onset) * to_source);
    h.clean_frames = std::llround(double(end - f.onset) * to_source);
    h.score = score.score;
    h.verdict = score.verdict;
    h.measures = m.m;
    h.reasons = score.reasons;
    h.peak_db = f.peak_db;
    return h;
}

// Best first; the good ones suggested, and always the best one so there is
// something to hear. The composite is offered, not chosen.
void add_drum(const AnalyzeRequest& r, const Signals& s, Drum drum, HitDoc& doc) {
    const Audio& signal = s.cut_from(drum);
    const std::vector<Found> found = hits_of(r, s, drum);
    const bool mix_given = r.kind == SourceKind::Mix && s.separated;
    std::vector<Measured> measured;
    for (const Found& f : found) measured.push_back(measure_hit_cleanliness(signal, mix_given ? &s.source : nullptr, f));
    const auto scores = score_hits(measured, drum, r.kind == SourceKind::Mix && !s.separated);
    std::vector<Hit> hits;
    for (std::size_t i = 0; i < found.size(); ++i) hits.push_back(make_hit(signal, found[i], measured[i], scores[i]));
    std::stable_sort(hits.begin(), hits.end(), [](const Hit& a, const Hit& b) { return a.score > b.score; });
    if (hits.size() > drumkit::kMaxHits / 2) hits.resize(drumkit::kMaxHits / 2);

    drumkit::Composite composite;
    composite.drum = drum;
    for (std::size_t i = 0; i < hits.size(); ++i) {
        Hit& h = hits[i];
        h.id = static_cast<std::uint32_t>(doc.hits.size() + 1);
        if (i == 0 || (i < kSuggestions && h.verdict == drumkit::Verdict::Good)) h.state = HitState::Suggested;
        if (h.score >= 40.0f && h.measures.likeness >= 0.6f && composite.hit_ids.size() < kCompositeMost)
            composite.hit_ids.push_back(h.id);
        doc.hits.push_back(h);
    }
    if (composite.hit_ids.size() >= kCompositeFrom) doc.composites.push_back(std::move(composite));
}

}  // namespace

std::string piece_path(const std::string& stem_path, Drum drum) {
    return stem_path + (drum == Drum::Kick ? ".kick.wav" : ".snare.wav");
}

bool analyze_file(const AnalyzeRequest& r, HitDoc& doc, std::string& error) {
    Signals s;
    if (!load_audio(r.path, s.source, error)) return false;
    doc = HitDoc{};
    const std::int64_t frames = s.source.frames();
    const std::int64_t start = std::min<std::int64_t>(std::llround(r.start_s * s.source.rate), frames);
    const std::int64_t end =
        r.end_s > 0.0 ? std::min<std::int64_t>(std::llround(r.end_s * s.source.rate), frames) : frames;
    if (start < 0 || end <= start) {
        error = "drum-kit: the region is outside the file";
        return false;
    }
    doc.source = {r.path, r.kind, s.source.rate, start, end};
    if (cancelled(r, error) || !prepare_signals(r, s, doc.separation, error) || cancelled(r, error)) return false;
    say(r, "finding hits");
    add_drum(r, s, Drum::Kick, doc);
    if (cancelled(r, error)) return false;
    add_drum(r, s, Drum::Snare, doc);
    if (cancelled(r, error)) return false;
    doc.kick = drumkit::default_choice(doc, Drum::Kick);
    doc.snare = drumkit::default_choice(doc, Drum::Snare);
    return true;
}

}  // namespace sonora::analyze::drumkit_extract
