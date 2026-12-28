// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/drumkit/hit_doc.h"

#include <algorithm>
#include <iterator>
#include <set>

namespace sonora::drumkit {

namespace {

bool check_choice(const HitDoc& doc, Drum drum, std::string& error) {
    const PieceChoice& c = doc.choice(drum);
    const std::string piece = std::string("the ") + drum_name(drum);
    if (c.mode == PieceMode::SingleHit) {
        const Hit* h = doc.hit(c.hit_id);
        if (h == nullptr || h->drum != drum) error = piece + " is made of a hit that is not in the list";
        else if (h->state == HitState::Rejected) error = piece + " is made of a hit that was rejected";
        else return true;
        return false;
    }
    if (c.mode == PieceMode::Composite && doc.composite(drum) == nullptr) {
        error = piece + " has no composite";
        return false;
    }
    if (c.mode == PieceMode::Set && std::none_of(doc.hits.begin(), doc.hits.end(), [&](const Hit& h) {
            return h.drum == drum && kept(h.state);
        })) {
        error = piece + " has no hits to keep";
        return false;
    }
    return true;
}

bool check_composites(const HitDoc& doc, std::string& error) {
    std::set<Drum> seen;
    for (const Composite& c : doc.composites) {
        if (!seen.insert(c.drum).second) {
            error = std::string("the ") + drum_name(c.drum) + " has two composites";
            return false;
        }
        std::set<std::uint32_t> parts;
        for (std::uint32_t id : c.hit_ids) {
            const Hit* h = doc.hit(id);
            if (h == nullptr || h->drum != c.drum || !parts.insert(id).second) {
                error = std::string("the ") + drum_name(c.drum) + " composite is made of a hit that is not in the list";
                return false;
            }
        }
        if (parts.size() < 2) {
            error = std::string("the ") + drum_name(c.drum) + " composite needs two hits or more";
            return false;
        }
    }
    return true;
}

}  // namespace

bool kind_from_word(const std::string& word, SourceKind& out) {
    for (std::size_t i = 0; i < std::size(kKindWords); ++i) {
        if (word != kKindWords[i]) continue;
        out = static_cast<SourceKind>(i);
        return true;
    }
    return false;
}

const PieceChoice& HitDoc::choice(Drum drum) const {
    switch (drum) {
        case Drum::Kick: return kick;
        case Drum::Snare: return snare;
        case Drum::HighTom: return high_tom;
        case Drum::MidTom: return mid_tom;
        case Drum::FloorTom: break;
    }
    return floor_tom;
}

const Hit* HitDoc::hit(std::uint32_t id) const {
    for (const Hit& h : hits) {
        if (h.id == id) return &h;
    }
    return nullptr;
}

const Composite* HitDoc::composite(Drum drum) const {
    for (const Composite& c : composites) {
        if (c.drum == drum) return &c;
    }
    return nullptr;
}

bool check_hit_doc(const HitDoc& doc, std::string& error) {
    const HitSource& s = doc.source;
    if (s.path.empty() || s.rate == 0 || s.region_start < 0 || s.region_end <= s.region_start) {
        error = "the list of hits does not say which part of which file they come from";
        return false;
    }
    if (doc.hits.size() > kMaxHits) {
        error = "the list has too many hits";
        return false;
    }
    std::set<std::uint32_t> ids;
    for (const Hit& h : doc.hits) {
        if (!ids.insert(h.id).second) {
            error = "two hits have the number " + std::to_string(h.id);
            return false;
        }
        if (h.onset_frame < s.region_start || h.onset_frame >= s.region_end || h.clean_frames < 0) {
            error = "hit " + std::to_string(h.id) + " is outside the region";
            return false;
        }
    }
    return check_composites(doc, error) && std::all_of(std::begin(kAllDrums), std::end(kAllDrums), [&](Drum d) {
               return check_choice(doc, d, error);
           });
}

PieceChoice default_choice(const HitDoc& doc, Drum drum) {
    const Hit* best = nullptr;
    for (const Hit& h : doc.hits) {
        if (h.drum == drum && kept(h.state) && (best == nullptr || h.score > best->score)) best = &h;
    }
    PieceChoice c;
    if (best != nullptr) {
        c.mode = PieceMode::SingleHit;
        c.hit_id = best->id;
    }
    return c;
}

}  // namespace sonora::drumkit
