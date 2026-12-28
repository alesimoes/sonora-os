// SPDX-License-Identifier: GPL-3.0-or-later
#include "build.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <map>
#include <vector>

#include "analyze.h"
#include "composite.h"
#include "cut.h"
#include "kit_audio.h"

namespace sonora::analyze::drumkit_extract {
namespace {

using drumkit::Drum;
using drumkit::DrumKit;
using drumkit::Hit;
using drumkit::HitDoc;
using drumkit::PieceMode;
using drumkit::Sample;

// The files of a document, each read once.
class Sources {
public:
    explicit Sources(const HitDoc& doc) : doc_(doc) {}

    bool cut(const Hit& h, Cut& out, std::string& error) {
        const Audio* a = audio(h.drum, error);
        if (!a) return false;
        const double to48 = 48000.0 / double(a->rate);
        const std::int64_t n = static_cast<std::int64_t>(a->mono.size());
        const std::int64_t onset = std::llround(double(h.onset_frame) * to48);
        if (h.onset_frame < 0 || h.clean_frames <= 0 || onset >= n) {
            error = "drum-kit: hit " + std::to_string(h.id) + " is outside its file";
            return false;
        }
        const std::int64_t end = onset + std::min<std::int64_t>(std::llround(double(h.clean_frames) * to48), n);
        out = cut_hit(a->mono, static_cast<std::size_t>(onset), static_cast<std::size_t>(end));
        return true;
    }

private:
    const Audio* audio(Drum drum, std::string& error) {
        std::string path = doc_.source.path;
        if (doc_.separation.used) {
            path = piece_path(doc_.separation.stem_path, drum);
            std::error_code ec;
            if (!std::filesystem::exists(path, ec)) path = doc_.separation.stem_path;
        }
        auto it = loaded_.find(path);
        if (it != loaded_.end()) return &it->second;
        Audio a;
        if (!load_audio(path, a, error)) return nullptr;
        return &loaded_.emplace(path, std::move(a)).first->second;
    }

    const HitDoc& doc_;
    std::map<std::string, Audio> loaded_;
};

Sample sample_of(const Cut& c, Drum drum, std::size_t hits, bool composite) {
    Sample s;
    s.drum = drum;
    s.audio = c.audio;
    s.anchor_frame = static_cast<float>(c.anchor);
    float peak = 0.0f;
    for (const float v : s.audio) peak = std::max(peak, std::fabs(v));
    s.level_db = 20.0f * std::log10(std::max(peak, 1e-6f));
    s.composite = composite;
    s.hits_averaged = static_cast<std::uint32_t>(std::max<std::size_t>(hits, 1));
    return s;
}

bool single(Sources& src, const HitDoc& doc, std::uint32_t id, Sample& out, std::string& error) {
    const Hit* h = doc.hit(id);
    if (!h) {
        error = "drum-kit: there is no hit " + std::to_string(id);
        return false;
    }
    Cut c;
    if (!src.cut(*h, c, error)) return false;
    out = sample_of(c, h->drum, 1, false);
    return true;
}

bool average(Sources& src, const HitDoc& doc, Drum drum, Sample& out, std::string& error) {
    const drumkit::Composite* comp = doc.composite(drum);
    std::vector<const Hit*> parts;
    if (comp)
        for (const std::uint32_t id : comp->hit_ids) {
            const Hit* h = doc.hit(id);
            if (h && h->drum == drum && h->state != drumkit::HitState::Rejected) parts.push_back(h);
        }
    if (parts.size() < 2) {
        error = "drum-kit: there are not two hits to average for this drum";
        return false;
    }
    std::stable_sort(parts.begin(), parts.end(), [](const Hit* a, const Hit* b) { return a->score > b->score; });
    std::vector<Cut> cuts(parts.size());
    for (std::size_t i = 0; i < parts.size(); ++i)
        if (!src.cut(*parts[i], cuts[i], error)) return false;
    out = sample_of(composite_of(cuts), drum, parts.size(), true);
    return true;
}

// Every kept hit: layers by level (under 6 dB of spread one, under 12 two,
// else up to four, two hits at least in each), the best of a layer as its
// round robins.
bool set(Sources& src, const HitDoc& doc, Drum drum, DrumKit& kit, std::string& error) {
    std::vector<const Hit*> kept;
    for (const Hit& h : doc.hits)
        if (h.drum == drum && drumkit::kept(h.state)) kept.push_back(&h);
    if (kept.empty()) {
        error = "drum-kit: no hit is kept for this drum";
        return false;
    }
    std::stable_sort(kept.begin(), kept.end(), [](const Hit* a, const Hit* b) { return a->peak_db < b->peak_db; });
    const float spread = kept.back()->peak_db - kept.front()->peak_db;
    std::size_t layers = spread < 6.0f ? 1 : spread < 12.0f ? 2 : drumkit::kMaxLayers;
    layers = std::max<std::size_t>(1, std::min(layers, kept.size() / 2));
    for (std::size_t l = 0; l < layers; ++l) {
        std::vector<const Hit*> group(kept.begin() + static_cast<std::ptrdiff_t>(l * kept.size() / layers),
                                      kept.begin() + static_cast<std::ptrdiff_t>((l + 1) * kept.size() / layers));
        std::stable_sort(group.begin(), group.end(), [](const Hit* a, const Hit* b) { return a->score > b->score; });
        if (group.size() > drumkit::kMaxRoundRobins) group.resize(drumkit::kMaxRoundRobins);
        for (std::size_t r = 0; r < group.size(); ++r) {
            Sample s;
            if (!single(src, doc, group[r]->id, s, error)) return false;
            s.layer = static_cast<std::uint32_t>(l);
            s.round_robin = static_cast<std::uint32_t>(r);
            kit.samples.push_back(std::move(s));
        }
    }
    return true;
}

bool piece(Sources& src, const HitDoc& doc, Drum drum, DrumKit& kit, std::string& error) {
    const drumkit::PieceChoice& choice = doc.choice(drum);
    if (choice.mode == PieceMode::None) return true;
    if (choice.mode == PieceMode::Set) return set(src, doc, drum, kit, error);
    Sample s;
    const bool ok = choice.mode == PieceMode::Composite ? average(src, doc, drum, s, error)
                                                        : single(src, doc, choice.hit_id, s, error);
    if (ok) kit.samples.push_back(std::move(s));
    return ok;
}

std::string clip(std::string s, std::size_t bytes) {
    if (s.size() <= bytes) return s;
    while (bytes > 0 && (static_cast<unsigned char>(s[bytes]) & 0xC0) == 0x80) --bytes;  // not inside a UTF-8 character
    s.resize(bytes);
    return s;
}

}  // namespace

bool render_audition(const HitDoc& doc, const std::string& id, Sample& out, std::string& error) {
    Sources src(doc);
    for (const Drum drum : drumkit::kAllDrums)
        if (id == std::string("composite-") + drumkit::drum_word(drum)) return average(src, doc, drum, out, error);
    char* end = nullptr;
    const unsigned long n = std::strtoul(id.c_str(), &end, 10);
    if (id.empty() || *end != '\0' || n > 0xFFFFFFFFul) {
        error = "drum-kit: --id is a hit number, or composite- and a drum (composite-kick)";
        return false;
    }
    return single(src, doc, static_cast<std::uint32_t>(n), out, error);
}

bool build_kit(const HitDoc& doc, const std::string& name, DrumKit& kit, std::string& error) {
    if (!drumkit::check_hit_doc(doc, error)) return false;
    kit = DrumKit{};
    kit.name = clip(name, drumkit::kMaxNameBytes);
    // The kit says where its sound came from (plan §12, rights).
    kit.source_note = clip("Cut from " + std::filesystem::path(doc.source.path).filename().string(),
                           drumkit::kMaxNoteBytes);
    Sources src(doc);
    for (const Drum drum : drumkit::kAllDrums)
        if (!piece(src, doc, drum, kit, error)) return false;
    if (kit.samples.empty()) {
        error = "drum-kit: nothing is chosen for the kit";
        return false;
    }
    return drumkit::check_kit(kit, error);
}

}  // namespace sonora::analyze::drumkit_extract
