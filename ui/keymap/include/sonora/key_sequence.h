// SPDX-License-Identifier: GPL-3.0-or-later
//
// Key sequences (ADR-0295): a binding key made of several chords, with at
// most one `<digits>` placeholder that captures keypad digits as the
// command's argument. Pro Tools recalls memory location 12 with keypad
// ". 1 2 ."; that is the sequence "numpad_period <digits> numpad_period".
//
// Neutral on purpose: no clock, no toolkit type. A sequence ends on its last
// chord, on Escape or on any chord that cannot continue it, never on a
// timeout, so every test is a list of chords and nothing else.
#pragma once

#include <string>
#include <vector>

#include "sonora/command.h"
#include "sonora/keymap.h"

namespace sonora {

// The key of the placeholder step in SequenceBinding::steps.
constexpr const char* kDigitsStep = "<digits>";

bool is_digits_step(const KeyChord& step);
// numpad_0..numpad_9 with no modifier: the only chords <digits> captures.
bool is_keypad_digit(const KeyChord& chord);

// --- loading (called by KeyMap::load_string) ---

// Whether a binding key is a sequence rather than one chord.
bool is_sequence_spec(const std::string& spec);
// Splits on single spaces and parses each chord. Refuses an empty step,
// fewer than two steps, and <digits> first, last or more than once (it needs
// a chord before it to start and one after it to end), or followed by a
// keypad digit (which the placeholder would swallow).
bool parse_sequence(const std::string& spec, std::vector<KeyChord>& steps,
                    std::string& why);
// A sequence with <digits> hands the digits to the command as its argument:
// the command must take one and the binding must not give its own.
bool check_sequence_argument(const std::vector<KeyChord>& steps, const CommandSpec& cmd,
                             bool binding_has_argument, std::string& why);
// Across the whole file: a single chord that is also the first chord of a
// sequence (it would fire and the sequence never start), two identical
// sequences, and a sequence that is a prefix of another (it would match first
// and the longer one could never be reached). `error` is "origin:line: key
// "...": reason", as every other load error.
bool check_sequence_conflicts(const std::vector<Binding>& singles,
                              const std::vector<SequenceBinding>& sequences,
                              const std::string& origin, std::string& error);

// --- matching (owned by the interface's key router) ---

// The router feeds every chord to the matcher before KeyMap::resolve():
//
//   NotStarted  the chord begins no sequence; resolve it as usual.
//   Pending     the chord was consumed; a sequence is open.
//   Matched     the chord completed `binding`; run it with `argument`.
//   Cancelled   the open sequence ended without a match. If `replay`, the
//               chord that ended it is handled as an ordinary key (resolved,
//               not fed again); Escape is swallowed (`replay` false). A
//               chord that ends one sequence and begins another is fed again
//               and answers Pending or Matched with `abandoned` set.
class SequenceMatcher {
public:
    enum class State { NotStarted, Pending, Matched, Cancelled };

    struct Result {
        State state = State::NotStarted;
        const SequenceBinding* binding = nullptr;  // Matched only
        std::string argument;                      // Matched only; digits as typed
        bool replay = false;                       // Cancelled only
        // An open sequence was dropped by this chord, which then began
        // another (Pending/Matched) or was replayed (Cancelled).
        bool abandoned = false;
    };

    // The map must outlive the matcher; a new map means a new matcher.
    explicit SequenceMatcher(const KeyMap& map) : map_(&map) {}

    Result feed(const KeyChord& chord);
    void cancel() { typed_.clear(); }
    // The first sequence the open chords still fit, nullptr when none is open.
    const SequenceBinding* pending_binding() const;
    bool pending() const { return !typed_.empty(); }
    // The digits captured so far in the open sequence ("12"), empty if none.
    std::string pending_digits() const;
    // The open sequence as typed, digits run together: "numpad_period 12".
    std::string pending_text() const;

private:
    const KeyMap* map_;
    std::vector<KeyChord> typed_;
};

}  // namespace sonora
