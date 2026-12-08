// SPDX-License-Identifier: GPL-3.0-or-later
//
// What the editor and the engine know about a sung take (ADR-0360 section 2):
// the pYIN contour, its vibrato-free centre, the pitch marks, the notes cut
// on the centre, and the key. The UI draws from it and the engine renders
// from it with the same code, so both see the same notes. Offline, allocates.
// Implemented by slice D2 (src/note_centre.cpp, src/key_estimate.cpp,
// src/voice_analysis.cpp); the marks by D1.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "sonora/pitch/marks.h"
#include "sonora/pitch/tracker.h"

namespace sonora::pitch {

// Samples of the analysed input. Notes never overlap; one that follows another
// without a gap starts where the other ends.
struct VoiceNote {
    std::size_t start = 0;
    std::size_t end = 0;
    double median_cents = 0.0;  // of the centre, from A4
    double drift_cents = 0.0;   // change of the centre across the note
    double vibrato_depth_cents = 0.0;
    double vibrato_rate_hz = 0.0;  // 0 when the note has no vibrato
    // The note is steady between these; before attack_end it glides in from
    // the previous note, after release_start it glides out.
    // start <= attack_end <= release_start <= end.
    std::size_t attack_end = 0;
    std::size_t release_start = 0;
};

// Pitch classes count from C: 0 = C, 9 = A.
struct KeyEstimate {
    int tonic = 0;
    bool minor = false;
    double confidence = 0.0;    // 0..1; below kKeyConfidenceMin the editor stays chromatic
    bool from_session = false;  // the session's key (ADR-0247), confidence 1
};

inline constexpr double kKeyConfidenceMin = 0.5;

struct VoiceAnalysis {
    Contour contour;                  // pYIN, 5 ms hop
    std::vector<float> centre_cents;  // one a contour frame; the source's own value where unvoiced
    PitchMarks marks;
    std::vector<VoiceNote> notes;
    KeyEstimate key;
};

struct NoteConfig {
    double centre_box_ms = 200.0;  // two boxes, odd reflection at the ends
    double split_cents = 60.0;     // the centre moved this far ...
    double split_hold_ms = 40.0;   // ... and stayed this long starts a note
    double min_note_ms = 80.0;     // shorter notes join a neighbour
    double onset_db = 6.0;         // an energy rise this large inside a voiced run starts a note
    double fault_cents = 200.0;    // a deviation past this from the centre is a tracking fault
};

// The centre contour of section 2.3: the voiced track smoothed by two boxes,
// unvoiced frames left at the source's value. `centre` gets one value a frame.
void centre_contour(const Contour& contour, const NoteConfig& config, std::vector<float>& centre);

// Notes from the centre and the input's energy. False with `why` when there
// is no voiced note at all; `notes` is then left empty.
bool segment_voice_notes(const std::vector<float>& mono, const Contour& contour,
                         const std::vector<float>& centre, const NoteConfig& config,
                         std::vector<VoiceNote>& notes, std::string& why);

// The duration-weighted pitch-class histogram against major and minor
// profiles (section 2.4). No notes: confidence 0.
KeyEstimate estimate_key(const std::vector<VoiceNote>& notes);

struct AnalysisConfig {
    NoteConfig notes;
    MarkConfig marks;
    // The session's key when it has one (ADR-0247); estimate_key otherwise.
    bool has_session_key = false;
    KeyEstimate session_key;
};

// The whole of section 2 on one mono input: pYIN, centre, marks, notes, key.
// False with `why` for the operator (not one voice, nothing voiced); `out` is
// then untouched.
bool analyse_voice(const std::vector<float>& mono, uint32_t rate, const AnalysisConfig& config,
                   VoiceAnalysis& out, std::string& why);

}  // namespace sonora::pitch
