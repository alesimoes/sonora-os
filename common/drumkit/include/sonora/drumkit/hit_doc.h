// SPDX-License-Identifier: GPL-3.0-or-later
//
// `sonora.drum_hits/1` (ADR-0400 section 7): what `sonora-analyze drum-kit
// analyze` found, what the user decided in the Drum Kit Maker, and what
// `build` makes a kit from. The command writes it, the window edits `state`
// and the choices, the command reads it back.
//
// Numbers and codes, not sentences: the window has the words, in the user's
// language. Positions are frames of the source file at its own rate.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "sonora/drumkit/kit.h"

namespace sonora::drumkit {

inline constexpr const char* kHitDocSchema = "sonora.drum_hits/1";
constexpr std::size_t kMaxHits = 4096;

// Mix and Drums are searched for kick and snare. The others are a file, or a
// region of one, with a single drum in it: the only way to toms, which the
// detector does not tell apart.
enum class SourceKind : std::uint8_t { Mix, Drums, Kick, Snare, HighTom, MidTom, FloorTom };
inline constexpr const char* kKindWords[] = {"mix", "drums", "kick", "snare", "high_tom", "mid_tom", "floor_tom"};

inline const char* kind_word(SourceKind k) { return kKindWords[static_cast<std::size_t>(k)]; }
bool kind_from_word(const std::string& word, SourceKind& out);
constexpr bool one_drum(SourceKind k) { return k >= SourceKind::Kick; }
// Only when one_drum(k).
constexpr Drum drum_of_kind(SourceKind k) {
    return static_cast<Drum>(static_cast<std::uint8_t>(k) - static_cast<std::uint8_t>(SourceKind::Kick));
}
// Whether a source of this kind is searched for `drum`.
constexpr bool searched_for(SourceKind k, Drum drum) { return one_drum(k) ? drum_of_kind(k) == drum : !is_tom(drum); }
enum class Verdict : std::uint8_t { Good, Usable, Poor };
// None: found, and neither proposed nor touched. Kept: Suggested or Accepted.
enum class HitState : std::uint8_t { None, Suggested, Accepted, Rejected };

enum class ReasonCode : std::uint8_t {
    NextHit,           // value: ms of the hit before the next one starts
    OtherInstruments,  // value: dB of the rest against the drum
    CymbalTail,        // value: dB of cymbal energy after 60 ms
    NotQuietBefore,    // value: dB left just before the hit
    Clipped,           // value: samples in the longest flat top
    UnlikeItsClass,    // value: 0..1 likeness to the class
    NoSeparator,       // value: 0; cut from a full mix, never Good
};

struct Reason {
    ReasonCode code = ReasonCode::NextHit;
    float value = 0.0f;
};

// The parts of the score, as measured.
struct HitMeasures {
    float free_ms = 0.0f;
    float before_db = 0.0f;
    float other_db = 0.0f;
    float cymbal_db = 0.0f;
    std::uint32_t clipped_run = 0;
    float likeness = 0.0f;
};

struct Hit {
    std::uint32_t id = 0;  // unique in the document, never reused
    Drum drum = Drum::Kick;
    std::int64_t onset_frame = 0;
    std::int64_t clean_frames = 0;  // usable length from the onset
    float score = 0.0f;             // 0..100
    Verdict verdict = Verdict::Poor;
    HitMeasures measures;
    std::vector<Reason> reasons;
    float peak_db = 0.0f;
    HitState state = HitState::None;
};

struct Composite {
    Drum drum = Drum::Kick;
    std::vector<std::uint32_t> hit_ids;  // 2 or more
};

// What one drum of the kit is made of.
enum class PieceMode : std::uint8_t {
    None,       // the kit has no such drum
    SingleHit,  // `hit_id`, the hit the user picked by ear: the default
    Composite,  // the document's composite of this drum
    Set,        // every kept hit, in layers and round robins
};

struct PieceChoice {
    PieceMode mode = PieceMode::None;
    std::uint32_t hit_id = 0;  // SingleHit only
};

struct HitSource {
    std::string path;
    SourceKind kind = SourceKind::Mix;
    std::uint32_t rate = 0;
    std::int64_t region_start = 0, region_end = 0;  // frames, end not included
};

struct SeparationUsed {
    bool used = false;  // false: the hits are cut from the source itself
    std::string stem_path, model, licence_label;
};

struct HitDoc {
    HitSource source;
    SeparationUsed separation;
    std::vector<Hit> hits;
    std::vector<Composite> composites;  // at most one per drum
    PieceChoice kick, snare, high_tom, mid_tom, floor_tom;

    const Hit* hit(std::uint32_t id) const;
    const Composite* composite(Drum drum) const;
    const PieceChoice& choice(Drum drum) const;
    PieceChoice& choice(Drum drum) { return const_cast<PieceChoice&>(static_cast<const HitDoc&>(*this).choice(drum)); }
};

inline bool kept(HitState s) { return s == HitState::Suggested || s == HitState::Accepted; }

// The choices agree with the hits: a single hit exists, is of that drum and
// was not rejected; a composite's parts exist; a set has a hit to keep.
bool check_hit_doc(const HitDoc& doc, std::string& error);

// What a new document proposes for `drum`: the best kept hit, alone. The
// owner preferred one good hit to the average (2026-12-27), so an average is
// only ever chosen by the user.
PieceChoice default_choice(const HitDoc& doc, Drum drum);

bool hit_doc_to_json(const HitDoc& doc, std::string& text, std::string& error);
bool hit_doc_from_json(const std::string& text, HitDoc& doc, std::string& error);

}  // namespace sonora::drumkit
