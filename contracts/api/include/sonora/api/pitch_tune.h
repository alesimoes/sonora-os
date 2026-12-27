// SPDX-License-Identifier: GPL-3.0-or-later
//
// The vocal pitch editor's edit list (ADR-0360 section 5). No protocol bump,
// no new command: the edit is the verb kTuneVerb of the existing
// `sample.edit` (ADR-0143 section 2 precedent), and its PARAM is the note
// list below. The engine analyses the ORIGINAL audio itself with common/pitch,
// so no contour crosses the wire; it renders a copy and submits one Compound.
// Nothing here reaches the audio thread.
//
//   PARAM    n=START:END:TARGET:CORR:DRIFT:VIB:TRANS
//                [:FORMANT[:GAIN[:VRATE:VDEPTH:VDELAY:VATTACK[:MSTART:MEND]]]];n=...
//            START, END  frames relative to the original region, START < END
//            TARGET      the note's target in cents from A4, shift included
//                        (the scale degree), kTuneTargetMin..kTuneTargetMax
//            CORR        percent of the way from the note's median to TARGET
//            DRIFT       percent of the centre's movement kept
//            VIB         percent of the singer's vibrato kept, up to 200
//            TRANS       ms over which the source glide is re-anchored to
//                        the targets; 0 keeps the singer's own timing
//            FORMANT     cents, kTuneFormantMin..kTuneFormantMax, default 0
//            GAIN        dB, kept to 0.01 dB, default 0
//            VRATE       added vibrato rate in Hz, kept to 0.01 Hz
//            VDEPTH      added vibrato depth in cents
//            VDELAY      ms into the note before the added vibrato starts
//            VATTACK     ms it takes to grow to VDEPTH
//            The four added-vibrato fields come together or not at all.
//            MSTART      frames the note's start is heard later than it was
//            MEND        sung (negative: earlier), and the same for its end
//                        (ADR-0398). Both or neither; the four fields before
//                        them are then printed even when zero. START, END and
//                        every other field stay in the original's time.
//   When any note is moved, every note in the list is held at its place (0
//            when it gives none) and the audio between listed notes
//            stretches; the audio's length never changes. Two notes that
//            touch still touch: MEND of the first is MSTART of the second.
//   Capability kCapabilityPitchTune in Hello::capabilities, present whenever
//            common/pitch is built (it has no optional dependency);
//            kCapabilityPitchTime when MSTART and MEND are understood too.
//
// The list has 1..kMaxTuneNotes notes in strictly increasing order that do
// not overlap (one may start where the previous ends). No space anywhere: the
// sample.edit line splits on spaces. Every refusal fills `why` with a reason
// the operator reads as a held notice. Whether the notes fit inside the region
// is the engine's check (tune_notes_fit). Numbers are parsed and printed by
// hand, as in pitch.h, so a locale with a decimal comma cannot change the wire.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "sonora/api/pitch.h"

namespace sonora::api {

inline constexpr const char* kCapabilityPitchTune = "pitch.tune";
inline constexpr const char* kCapabilityPitchTime = "pitch.tune.time";
inline constexpr const char* kTuneVerb = "tune";

// A whole lead vocal corrected at once: five minutes at three notes a second
// is 900. A corrected note prints about 40 characters, so that many fit; a
// list of notes with every field set reaches the character limit first and
// is refused with the same advice.
inline constexpr std::size_t kMaxTuneNotes = 1500;
// Below the wire's kMaxText (64 KiB) with room for the rest of the line.
inline constexpr std::size_t kMaxTuneParamChars = 60 * 1024;

// Four octaves either side of A4 covers every voice.
inline constexpr int32_t kTuneTargetMin = -4800;
inline constexpr int32_t kTuneTargetMax = 4800;
inline constexpr int32_t kTunePercentMax = 100;
inline constexpr int32_t kTuneVibratoPercentMax = 200;
inline constexpr int32_t kTuneTransitionMsMax = 1000;
// The range of the LP-PSOLA render (ADR-0360 section 4, as amended): beyond
// it the result is refused.
inline constexpr int32_t kTuneFormantMin = -700;
inline constexpr int32_t kTuneFormantMax = 700;
inline constexpr double kTuneGainDbMin = -48.0;
inline constexpr double kTuneGainDbMax = 12.0;
inline constexpr double kTuneVibratoRateMaxHz = 12.0;
inline constexpr int32_t kTuneVibratoDepthMax = 200;
inline constexpr int32_t kTuneVibratoTimeMsMax = 5000;
// Ten seconds at 192 kHz: past any correction of a performance.
inline constexpr int32_t kTuneMoveMax = 1920000;
// A note is stretched or squeezed to at most this many times its length.
inline constexpr int64_t kTuneStretchMax = 4;

// Defaults are the "natural" edit of ADR-0360 section 3.
struct TuneNote {
    uint64_t start = 0;
    uint64_t end = 0;
    int32_t target_cents = 0;
    int32_t correction_pct = 100;
    int32_t drift_pct = 50;
    int32_t vibrato_pct = 100;
    int32_t transition_ms = 0;
    int32_t formant_cents = 0;
    double gain_db = 0.0;
    double vibrato_rate_hz = 0.0;
    int32_t vibrato_depth_cents = 0;
    int32_t vibrato_delay_ms = 0;
    int32_t vibrato_attack_ms = 0;
    int32_t move_start = 0;  // frames, positive is later
    int32_t move_end = 0;
};

inline bool tune_moved(const TuneNote& n) { return n.move_start != 0 || n.move_end != 0; }
// Where the note is heard, in frames of the region. Signed: a move not yet
// validated may name a place before the region.
inline int64_t tune_heard_start(const TuneNote& n) { return int64_t(n.start) + n.move_start; }
inline int64_t tune_heard_end(const TuneNote& n) { return int64_t(n.end) + n.move_end; }

struct TuneSpec {
    std::vector<TuneNote> notes;
};

namespace detail {

inline bool tune_refuse(std::string& why, const std::string& reason) {
    why = "tune: " + reason;
    return false;
}

inline bool tune_int_in(int32_t v, int32_t lo, int32_t hi) { return v >= lo && v <= hi; }

inline std::string tune_range(int32_t lo, int32_t hi) {
    return std::to_string(lo) + ".." + std::to_string(hi);
}

inline bool tune_has_added_vibrato(const TuneNote& n) {
    return pitch_gain_centi(n.vibrato_rate_hz) != 0 || n.vibrato_depth_cents != 0 ||
           n.vibrato_delay_ms != 0 || n.vibrato_attack_ms != 0;
}

// The per-note field checks; order and overlap are validate_tune_spec's.
inline bool validate_tune_note(const TuneNote& n, const std::string& label, std::string& why) {
    if (n.end > kPitchMaxFrame) return tune_refuse(why, label + " ends past the last frame");
    if (n.start >= n.end) return tune_refuse(why, label + " is empty (start not before end)");
    if (!tune_int_in(n.target_cents, kTuneTargetMin, kTuneTargetMax)) {
        return tune_refuse(why, label + " target " + std::to_string(n.target_cents) +
                                    " cents is outside " + tune_range(kTuneTargetMin, kTuneTargetMax));
    }
    if (!tune_int_in(n.correction_pct, 0, kTunePercentMax)) {
        return tune_refuse(why, label + " correction is outside 0..100 %");
    }
    if (!tune_int_in(n.drift_pct, 0, kTunePercentMax)) {
        return tune_refuse(why, label + " drift is outside 0..100 %");
    }
    if (!tune_int_in(n.vibrato_pct, 0, kTuneVibratoPercentMax)) {
        return tune_refuse(why, label + " vibrato is outside 0..200 %");
    }
    if (!tune_int_in(n.transition_ms, 0, kTuneTransitionMsMax)) {
        return tune_refuse(why, label + " transition is outside 0..1000 ms");
    }
    if (!tune_int_in(n.formant_cents, kTuneFormantMin, kTuneFormantMax)) {
        return tune_refuse(why, label + " formant " + std::to_string(n.formant_cents) +
                                    " cents is outside -700..700");
    }
    // Written so a NaN fails these too.
    if (!(n.gain_db >= kTuneGainDbMin && n.gain_db <= kTuneGainDbMax)) {
        return tune_refuse(why, label + " gain is outside -48..12 dB");
    }
    if (!(n.vibrato_rate_hz >= 0.0 && n.vibrato_rate_hz <= kTuneVibratoRateMaxHz)) {
        return tune_refuse(why, label + " added vibrato rate is outside 0..12 Hz");
    }
    if (!tune_int_in(n.vibrato_depth_cents, 0, kTuneVibratoDepthMax)) {
        return tune_refuse(why, label + " added vibrato depth is outside 0..200 cents");
    }
    if (n.vibrato_depth_cents > 0 && pitch_gain_centi(n.vibrato_rate_hz) == 0) {
        return tune_refuse(why, label + " added vibrato has a depth but no rate");
    }
    if (!tune_int_in(n.vibrato_delay_ms, 0, kTuneVibratoTimeMsMax) ||
        !tune_int_in(n.vibrato_attack_ms, 0, kTuneVibratoTimeMsMax)) {
        return tune_refuse(why, label + " added vibrato delay or attack is outside 0..5000 ms");
    }
    if (!tune_int_in(n.move_start, -kTuneMoveMax, kTuneMoveMax) ||
        !tune_int_in(n.move_end, -kTuneMoveMax, kTuneMoveMax)) {
        return tune_refuse(why, label + " is moved too far in time");
    }
    const int64_t sung = int64_t(n.end - n.start);
    const int64_t heard = tune_heard_end(n) - tune_heard_start(n);
    if (tune_heard_start(n) < 0) return tune_refuse(why, label + " is moved before the region");
    if (heard <= 0 || heard * kTuneStretchMax < sung || heard > sung * kTuneStretchMax) {
        return tune_refuse(why, label + " is stretched past 4 times or squeezed below a quarter");
    }
    return true;
}

// `n` against the note before it, in the original's time and as heard.
inline bool validate_tune_order(const TuneNote& prev, const TuneNote& n, const std::string& label,
                                std::string& why) {
    if (n.start <= prev.start) {
        return tune_refuse(why, label + " does not start after the note before it");
    }
    if (n.start < prev.end) return tune_refuse(why, label + " overlaps the note before it");
    const int64_t gap = tune_heard_start(n) - tune_heard_end(prev);
    if (n.start == prev.end) {
        if (gap == 0) return true;
        return tune_refuse(why, label + " is moved away from the note it touches");
    }
    if (gap <= 0) return tune_refuse(why, label + " is moved onto the note before it");
    return true;
}

}  // namespace detail

// The checks parse applies, for a client that builds a spec by hand: count,
// order, overlap and every field's range.
inline bool validate_tune_spec(const TuneSpec& spec, std::string& why) {
    if (spec.notes.empty()) return detail::tune_refuse(why, "no notes to edit");
    if (spec.notes.size() > kMaxTuneNotes) {
        return detail::tune_refuse(why, std::to_string(spec.notes.size()) +
                                            " notes, at most " + std::to_string(kMaxTuneNotes) +
                                            "; split the region and tune each part");
    }
    for (std::size_t i = 0; i < spec.notes.size(); ++i) {
        const TuneNote& n = spec.notes[i];
        const std::string label = detail::pitch_note_label(i);
        if (!detail::validate_tune_note(n, label, why)) return false;
        if (i > 0 && !detail::validate_tune_order(spec.notes[i - 1], n, label, why)) return false;
    }
    return true;
}

// The engine's check against the original region: no note may end past it, as
// sung or as heard, and a note at the region's edge stays there (there is no
// audio to fill the hole it would leave).
inline bool tune_notes_fit(const TuneSpec& spec, uint64_t region_length, std::string& why) {
    for (std::size_t i = 0; i < spec.notes.size(); ++i) {
        if (spec.notes[i].end > region_length) {
            return detail::tune_refuse(why, detail::pitch_note_label(i) + " ends past the region (" +
                                                std::to_string(spec.notes[i].end) + " > " +
                                                std::to_string(region_length) + " frames)");
        }
        const TuneNote& n = spec.notes[i];
        if (tune_heard_end(n) > int64_t(region_length)) {
            return detail::tune_refuse(why, detail::pitch_note_label(i) +
                                                " is moved past the region's end");
        }
        if ((n.start == 0 && n.move_start != 0) || (n.end == region_length && n.move_end != 0)) {
            return detail::tune_refuse(why, detail::pitch_note_label(i) +
                                                " is moved off the region's edge; extend the "
                                                "region first");
        }
    }
    return true;
}

// The seven leading fields always print; the optional groups are omitted from
// the end while they are zero, so the shortest form is canonical.
inline std::string format_tune_param(const TuneSpec& spec) {
    std::string s;
    for (std::size_t i = 0; i < spec.notes.size(); ++i) {
        const TuneNote& n = spec.notes[i];
        if (i != 0) s += ';';
        s += "n=" + std::to_string(n.start) + ':' + std::to_string(n.end) + ':' +
             std::to_string(n.target_cents) + ':' + std::to_string(n.correction_pct) + ':' +
             std::to_string(n.drift_pct) + ':' + std::to_string(n.vibrato_pct) + ':' +
             std::to_string(n.transition_ms);
        const int32_t gain = detail::pitch_gain_centi(n.gain_db);
        const bool moved = tune_moved(n);
        const bool added = moved || detail::tune_has_added_vibrato(n);
        if (n.formant_cents != 0 || gain != 0 || added) s += ':' + std::to_string(n.formant_cents);
        if (gain != 0 || added) s += ':' + detail::format_pitch_centi(gain);
        if (added) {
            s += ':' + detail::format_pitch_centi(detail::pitch_gain_centi(n.vibrato_rate_hz)) +
                 ':' + std::to_string(n.vibrato_depth_cents) + ':' +
                 std::to_string(n.vibrato_delay_ms) + ':' + std::to_string(n.vibrato_attack_ms);
        }
        if (moved) s += ':' + std::to_string(n.move_start) + ':' + std::to_string(n.move_end);
    }
    return s;
}

namespace detail {

// [-]digits; the range is validate_tune_note's.
inline bool parse_tune_move(const std::string& s, int32_t& out) {
    const bool neg = !s.empty() && s[0] == '-';
    uint64_t v = 0;
    if (!parse_pitch_frame(neg ? s.substr(1) : s, v) || v > uint64_t(INT32_MAX)) return false;
    out = neg ? -int32_t(v) : int32_t(v);
    return true;
}

// One "n=..." item into `n`; false with `why` naming the field.
inline bool parse_tune_note(const std::string& item, const std::string& label, TuneNote& n,
                            std::string& why) {
    if (item.compare(0, 2, "n=") != 0) return tune_refuse(why, label + " does not start with n=");
    const std::vector<std::string> f = split_pitch(item.substr(2), ':');
    if (f.size() != 7 && f.size() != 8 && f.size() != 9 && f.size() != 13 && f.size() != 15) {
        return tune_refuse(why, label + " needs START:END:TARGET:CORR:DRIFT:VIB:TRANS"
                                        "[:FORMANT[:GAIN[:VRATE:VDEPTH:VDELAY:VATTACK"
                                        "[:MSTART:MEND]]]]");
    }
    if (!parse_pitch_frame(f[0], n.start)) {
        return tune_refuse(why, label + " start '" + f[0] + "' is not a frame number");
    }
    if (!parse_pitch_frame(f[1], n.end)) {
        return tune_refuse(why, label + " end '" + f[1] + "' is not a frame number");
    }
    struct IntField {
        std::size_t index;
        int32_t* out;
        const char* name;
    };
    const IntField ints[] = {
        {2, &n.target_cents, "target"},     {3, &n.correction_pct, "correction"},
        {4, &n.drift_pct, "drift"},         {5, &n.vibrato_pct, "vibrato"},
        {6, &n.transition_ms, "transition"}, {7, &n.formant_cents, "formant"},
        {10, &n.vibrato_depth_cents, "added vibrato depth"},
        {11, &n.vibrato_delay_ms, "added vibrato delay"},
        {12, &n.vibrato_attack_ms, "added vibrato attack"},
    };
    for (const IntField& field : ints) {
        if (field.index >= f.size()) continue;
        if (!parse_pitch_int(f[field.index], *field.out)) {
            return tune_refuse(why, label + ' ' + field.name + " '" + f[field.index] +
                                        "' is not a whole number");
        }
    }
    int32_t centi = 0;
    if (f.size() > 8) {
        if (!parse_pitch_centi(f[8], centi)) {
            return tune_refuse(why, label + " gain '" + f[8] + "' is not a number of dB");
        }
        n.gain_db = centi / 100.0;
    }
    if (f.size() > 9) {
        if (!parse_pitch_centi(f[9], centi)) {
            return tune_refuse(why, label + " added vibrato rate '" + f[9] + "' is not a number of Hz");
        }
        n.vibrato_rate_hz = centi / 100.0;
    }
    if (f.size() > 13 && (!parse_tune_move(f[13], n.move_start) || !parse_tune_move(f[14], n.move_end))) {
        return tune_refuse(why, label + " move '" + f[13] + ':' + f[14] + "' is not two frame counts");
    }
    return true;
}

}  // namespace detail

// On success `spec` holds the notes; on refusal it is left as it was and
// `why` says what is wrong.
inline bool parse_tune_param(const std::string& text, TuneSpec& spec, std::string& why) {
    if (text.empty()) return detail::tune_refuse(why, "no notes to edit");
    if (text.size() > kMaxTuneParamChars) {
        return detail::tune_refuse(why, "note list is longer than " +
                                            std::to_string(kMaxTuneParamChars) +
                                            " characters; split the region and tune each part");
    }
    const std::vector<std::string> items = detail::split_pitch(text, ';');
    if (items.size() > kMaxTuneNotes) {
        return detail::tune_refuse(why, std::to_string(items.size()) + " notes, at most " +
                                            std::to_string(kMaxTuneNotes) +
                                            "; split the region and tune each part");
    }
    TuneSpec out;
    out.notes.reserve(items.size());
    for (std::size_t i = 0; i < items.size(); ++i) {
        TuneNote n;
        if (!detail::parse_tune_note(items[i], detail::pitch_note_label(i), n, why)) return false;
        out.notes.push_back(n);
    }
    if (!validate_tune_spec(out, why)) return false;
    spec = std::move(out);
    return true;
}

}  // namespace sonora::api
