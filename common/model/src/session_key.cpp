// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/model/session_key.h"

#include <cctype>

namespace sonora::model {

namespace {

const char* const kTonicNames[kKeyTonics] = {"C",  "C#", "D",  "D#", "E",  "F",
                                             "F#", "G",  "G#", "A",  "A#", "B"};

// Semitones above C of the natural notes A..G.
constexpr int kLetterSemitone[7] = {9, 11, 0, 2, 4, 5, 7};

std::string lower_trimmed(const std::string& s) {
    std::size_t b = 0, e = s.size();
    while (b < e && std::isspace(static_cast<unsigned char>(s[b]))) ++b;
    while (e > b && std::isspace(static_cast<unsigned char>(s[e - 1]))) --e;
    std::string out;
    for (std::size_t i = b; i < e; ++i) {
        out += static_cast<char>(std::tolower(static_cast<unsigned char>(s[i])));
    }
    return out;
}

bool mode_of(const std::string& word, KeyMode& mode) {
    if (word.empty() || word == "major" || word == "maj") {
        mode = KeyMode::Major;
        return true;
    }
    if (word == "minor" || word == "min" || word == "m") {
        mode = KeyMode::Minor;
        return true;
    }
    return false;
}

}  // namespace

SessionKey key_from_analysis(int tonic, bool minor) {
    SessionKey k;
    if (tonic < 0 || tonic >= kKeyTonics) return k;
    k.set = true;
    k.tonic = static_cast<std::uint8_t>(tonic);
    k.mode = minor ? KeyMode::Minor : KeyMode::Major;
    return k;
}

std::string session_key_text(const SessionKey& k) {
    if (!k.set || k.tonic >= kKeyTonics) return {};
    return std::string(kTonicNames[k.tonic]) + (k.mode == KeyMode::Minor ? " minor" : " major");
}

bool parse_session_key(const std::string& text, SessionKey& out, std::string& why) {
    const std::string t = lower_trimmed(text);
    if (t.empty() || t == "none") {
        out = SessionKey{};
        return true;
    }
    const auto refuse = [&] {
        why = "\"" + text +
              "\" is not a key; type a tonic and a mode (\"A minor\", \"Bb major\") or \"none\"";
        return false;
    };
    if (t[0] < 'a' || t[0] > 'g') return refuse();
    int semitone = kLetterSemitone[t[0] - 'a'];
    std::size_t at = 1;
    if (at < t.size() && (t[at] == '#' || t[at] == 'b')) {
        // A "b" right after the letter can only be a flat: no mode word
        // starts with one.
        semitone += t[at] == '#' ? 1 : -1;
        ++at;
    }
    while (at < t.size() && std::isspace(static_cast<unsigned char>(t[at]))) ++at;
    KeyMode mode = KeyMode::Major;
    if (!mode_of(t.substr(at), mode)) return refuse();
    out = key_from_analysis((semitone + kKeyTonics) % kKeyTonics, mode == KeyMode::Minor);
    return true;
}

bool read_canonical_key(const std::string& text, SessionKey& out) {
    for (int tonic = 0; tonic < kKeyTonics; ++tonic) {
        for (const bool minor : {false, true}) {
            const SessionKey k = key_from_analysis(tonic, minor);
            if (session_key_text(k) == text) {
                out = k;
                return true;
            }
        }
    }
    return false;
}

std::string session_key_problem(const SessionKey& k) {
    if (k.set) {
        if (k.tonic >= kKeyTonics) return "the tonic must be from 0 (C) to 11 (B)";
        if (k.mode != KeyMode::Major && k.mode != KeyMode::Minor) return "the mode is not known";
        return {};
    }
    if (k.tonic != 0 || k.mode != KeyMode::Major) return "an unset key has no tonic or mode";
    return {};
}

}  // namespace sonora::model
