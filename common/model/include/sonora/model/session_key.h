// SPDX-License-Identifier: GPL-3.0-or-later
//
// The session key (ADR-0247, session format 29): a tonic and a mode, or no
// key at all. Its own header so model.h only grows by one member.
//
// Text is the one form the file, the wire and the interface share: "A minor",
// "C# major", sharps for the black keys, as the key analysis reports its
// tonic_name (ADR-0066 §4). No key is written as nothing at all.
#pragma once

#include <cstdint>
#include <string>

namespace sonora::model {

enum class KeyMode : std::uint8_t { Major, Minor };

struct SessionKey {
    bool set = false;
    std::uint8_t tonic = 0;   // 0 = C ... 11 = B
    KeyMode mode = KeyMode::Major;
    bool operator==(const SessionKey& o) const {
        return set == o.set && tonic == o.tonic && mode == o.mode;
    }
    bool operator!=(const SessionKey& o) const { return !(*this == o); }
};

inline constexpr std::uint8_t kKeyTonics = 12;

// A set key from the key analysis' figures (ADR-0066 §4: tonic 0..11, the
// mode); unset when the tonic is out of range.
SessionKey key_from_analysis(int tonic, bool minor);

// "A minor"; empty for no key.
std::string session_key_text(const SessionKey& k);

// What an operator types: "A minor", "a min", "Bb major", "F#m", "C".
// "none" or nothing clears the key. False, with `why`, for anything else.
bool parse_session_key(const std::string& text, SessionKey& out, std::string& why);

// Exactly session_key_text() of a set key: what the file and the wire hold,
// so each key has one spelling.
bool read_canonical_key(const std::string& text, SessionKey& out);

// Empty when `k` is valid. An unset key is tonic 0, major, so two unset keys
// compare equal and a document has one way to say "no key".
std::string session_key_problem(const SessionKey& k);

}  // namespace sonora::model
