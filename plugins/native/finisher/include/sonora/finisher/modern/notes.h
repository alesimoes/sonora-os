// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Master's Notes stage (ADR-0356 section 19; plan finisher.role_rack
// 11h, 5.3), Modern only, after Air and before Trim: four peaking bells,
// per instance, that the rack tools fit to a measured residual. Per note n:
// `noteN_hz` 40-16k, `noteN_db` -12..+6 (default 0), `noteN_q` 0.5-12
// (default 2). Default centres 125, 500, 1000, 4000 Hz.
//
// Contract slice (PR B): inert, process() touches nothing for any value. PR
// C designs each bell matched (Vicanek 2016) as an SVF, ramped over 20 ms,
// and keeps the rule fixed here: a settled 0 dB bell is skipped, and with all
// four at 0 dB the stage runs nothing, bit-identical. Latency 0.
//
// Real time: nothing allocates after prepare().
#pragma once

#include <array>
#include <cstdint>

#include "sonora/rt.h"

namespace sonora::finisher::modern {

inline constexpr std::uint32_t kNoteCount = 4;
inline constexpr std::array<float, kNoteCount> kNoteDefaultHz = {125.0f, 500.0f, 1000.0f, 4000.0f};
inline constexpr float kNoteDefaultQ = 2.0f;

struct NoteAsk {
    float hz = 1000.0f, db = 0.0f, q = kNoteDefaultQ;
};
struct NotesAsk {
    std::array<NoteAsk, kNoteCount> notes = {NoteAsk{kNoteDefaultHz[0]}, NoteAsk{kNoteDefaultHz[1]},
                                             NoteAsk{kNoteDefaultHz[2]}, NoteAsk{kNoteDefaultHz[3]}};
};

// A bell at 0 dB (or not a number) is neutral whatever its centre and Q.
bool note_neutral(const NoteAsk& ask) noexcept SONORA_RT;
bool notes_neutral(const NotesAsk& ask) noexcept SONORA_RT;

class NotesStage {
public:
    bool prepare(double sample_rate, std::uint32_t channels) noexcept;
    void reset() noexcept SONORA_RT;
    void process(float* const* io, std::uint32_t frames, const NotesAsk& ask) noexcept SONORA_RT;

private:
    double rate_ = 0.0;
    std::uint32_t channels_ = 0;
};

}  // namespace sonora::finisher::modern
