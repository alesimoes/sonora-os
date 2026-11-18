// SPDX-License-Identifier: GPL-3.0-or-later
//
// Key sequences: the grammar, the load-time conflict checks and the matcher
// (ADR-0295). See key_sequence.h.

#include "sonora/key_sequence.h"

#include <algorithm>
#include <cstddef>

namespace sonora {

bool is_digits_step(const KeyChord& step) {
    return step.key == kDigitsStep && step.mods == kModNone;
}

bool is_keypad_digit(const KeyChord& chord) {
    return chord.mods == kModNone && chord.key.size() == 8 &&
           chord.key.compare(0, 7, "numpad_") == 0 && chord.key[7] >= '0' &&
           chord.key[7] <= '9';
}

bool is_sequence_spec(const std::string& spec) {
    return spec.find(' ') != std::string::npos;
}

namespace {

std::vector<std::string> split_on_spaces(const std::string& spec) {
    std::vector<std::string> parts;
    std::size_t start = 0;
    for (;;) {
        const std::size_t sp = spec.find(' ', start);
        parts.push_back(spec.substr(start, sp - start));
        if (sp == std::string::npos) return parts;
        start = sp + 1;
    }
}

std::size_t digits_index(const std::vector<KeyChord>& steps) {
    for (std::size_t i = 0; i < steps.size(); ++i) {
        if (is_digits_step(steps[i])) return i;
    }
    return steps.size();
}

bool has_digits(const std::vector<KeyChord>& steps) {
    return digits_index(steps) != steps.size();
}

std::string key_at(const std::string& origin, const Binding& b) {
    return origin + ":" + std::to_string(b.line) + ": key \"" + b.spec + "\": ";
}

std::string where(const Binding& b) {
    return "\"" + b.spec + "\" on line " + std::to_string(b.line);
}

// Two steps that some chord could satisfy both of: equal, or <digits> against
// a keypad digit (which <digits> would capture).
bool steps_overlap(const KeyChord& a, const KeyChord& b) {
    if (a == b) return true;
    return (is_digits_step(a) && is_keypad_digit(b)) ||
           (is_digits_step(b) && is_keypad_digit(a));
}

bool is_prefix(const std::vector<KeyChord>& shorter, const std::vector<KeyChord>& longer) {
    return shorter.size() <= longer.size() &&
           std::equal(shorter.begin(), shorter.end(), longer.begin(), steps_overlap);
}

enum class Fit { No, Prefix, Full };

// How far `typed` follows `steps`. The placeholder takes every keypad digit
// in a row; parse_sequence() has made sure the step after it is not one, so
// taking them all is never wrong.
Fit fit(const std::vector<KeyChord>& steps, const std::vector<KeyChord>& typed,
        std::string& digits) {
    digits.clear();
    std::size_t j = 0;
    for (const KeyChord& step : steps) {
        if (j == typed.size()) return Fit::Prefix;
        if (is_digits_step(step)) {
            if (!is_keypad_digit(typed[j])) return Fit::No;
            while (j < typed.size() && is_keypad_digit(typed[j])) {
                digits.push_back(typed[j].key[7]);
                ++j;
            }
            continue;
        }
        if (typed[j] != step) return Fit::No;
        ++j;
    }
    return j == typed.size() ? Fit::Full : Fit::No;
}

bool is_escape(const KeyChord& chord) {
    return chord.mods == kModNone && chord.key == "escape";
}

}  // namespace

bool parse_sequence(const std::string& spec, std::vector<KeyChord>& steps,
                    std::string& why) {
    steps.clear();
    const std::vector<std::string> parts = split_on_spaces(spec);
    if (parts.size() < 2) {
        why = "a sequence needs at least two chords";
        return false;
    }
    for (const std::string& part : parts) {
        if (part.empty()) {
            why = "chords in a sequence are separated by exactly one space";
            return false;
        }
        KeyChord chord;
        if (part == kDigitsStep) {
            if (has_digits(steps)) {
                why = "<digits> may appear only once in a sequence";
                return false;
            }
            chord.key = kDigitsStep;
        } else {
            std::string chord_why;
            if (!KeyMap::parse_chord(part, chord, chord_why)) {
                why = "\"" + part + "\": " + chord_why;
                return false;
            }
        }
        steps.push_back(chord);
    }
    const std::size_t d = digits_index(steps);
    if (d == 0) {
        why = "<digits> cannot start a sequence: digits alone must stay ordinary keys";
        return false;
    }
    if (d == steps.size() - 1) {
        why = "<digits> cannot end a sequence: it needs a chord after it to finish";
        return false;
    }
    if (d < steps.size() && is_keypad_digit(steps[d + 1])) {
        why = "the chord after <digits> cannot be a keypad digit: <digits> would take it";
        return false;
    }
    return true;
}

bool check_sequence_argument(const std::vector<KeyChord>& steps, const CommandSpec& cmd,
                             bool binding_has_argument, std::string& why) {
    if (!has_digits(steps)) return true;
    if (!cmd.takes_argument) {
        why = "command \"" + std::string(cmd.id) +
              "\" does not take an argument, so it cannot take <digits>";
        return false;
    }
    if (binding_has_argument) {
        why = "<digits> is the argument; the binding cannot give one as well";
        return false;
    }
    return true;
}

bool check_sequence_conflicts(const std::vector<Binding>& singles,
                              const std::vector<SequenceBinding>& sequences,
                              const std::string& origin, std::string& error) {
    for (std::size_t i = 0; i < sequences.size(); ++i) {
        const SequenceBinding& s = sequences[i];
        for (const Binding& single : singles) {
            if (single.chord == s.steps.front()) {
                error = key_at(origin, s.binding) + "its first chord is bound on its own by " +
                        where(single) + ", so the sequence could never start";
                return false;
            }
        }
        for (std::size_t j = 0; j < i; ++j) {
            const SequenceBinding& earlier = sequences[j];
            if (earlier.steps.size() == s.steps.size() && is_prefix(earlier.steps, s.steps)) {
                error = key_at(origin, s.binding) + "is the same sequence as " +
                        where(earlier.binding);
                return false;
            }
            if (is_prefix(earlier.steps, s.steps) || is_prefix(s.steps, earlier.steps)) {
                error = key_at(origin, s.binding) + "one of it and " + where(earlier.binding) +
                        " starts the other, so the longer could never be reached";
                return false;
            }
        }
    }
    return true;
}

SequenceMatcher::Result SequenceMatcher::feed(const KeyChord& chord) {
    Result r;
    if (pending() && is_escape(chord)) {
        typed_.clear();
        r.state = State::Cancelled;
        return r;
    }
    typed_.push_back(chord);
    bool open = false;
    std::string digits;
    for (const SequenceBinding& s : map_->sequences()) {
        const Fit f = fit(s.steps, typed_, digits);
        if (f == Fit::Full) {
            typed_.clear();
            r.state = State::Matched;
            r.binding = &s;
            r.argument = digits;
            return r;
        }
        open = open || f == Fit::Prefix;
    }
    if (open) {
        r.state = State::Pending;
        return r;
    }
    const bool was_pending = typed_.size() > 1;
    typed_.clear();
    if (!was_pending) return r;
    // The chord that broke the open sequence may begin another one.
    Result again = feed(chord);
    if (again.state == State::NotStarted) {
        again.state = State::Cancelled;
        again.replay = true;
    }
    again.abandoned = true;
    return again;
}

const SequenceBinding* SequenceMatcher::pending_binding() const {
    std::string digits;
    for (const SequenceBinding& s : map_->sequences()) {
        if (fit(s.steps, typed_, digits) == Fit::Prefix) return &s;
    }
    return nullptr;
}

std::string SequenceMatcher::pending_digits() const {
    std::string digits;
    for (const KeyChord& c : typed_) {
        if (is_keypad_digit(c)) digits.push_back(c.key[7]);
    }
    return digits;
}

std::string SequenceMatcher::pending_text() const {
    std::string text;
    bool in_digits = false;
    for (const KeyChord& c : typed_) {
        const bool digit = is_keypad_digit(c);
        if (digit && in_digits) {
            text.push_back(c.key[7]);
            continue;
        }
        if (!text.empty()) text.push_back(' ');
        text += digit ? std::string(1, c.key[7]) : KeyMap::chord_to_string(c);
        in_digits = digit;
    }
    return text;
}

}  // namespace sonora
