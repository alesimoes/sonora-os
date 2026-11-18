// SPDX-License-Identifier: GPL-3.0-or-later
//
// Key sequences (ADR-0295): the grammar, its load errors and the matcher.

#include <cstdio>
#include <string>
#include <vector>

#include "sonora/key_sequence.h"
#include "sonora/key_sequence_fake.h"
#include "sonora/keymap.h"

using namespace sonora;

namespace {

int failures = 0;

#define CHECK(cond)                                                          \
    do {                                                                     \
        if (!(cond)) {                                                       \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++failures;                                                      \
        }                                                                    \
    } while (0)

std::string profile(const std::string& bindings) {
    return "{\n\"name\": \"t\",\n\"bindings\": {\n" + bindings + "\n}\n}\n";
}

const char* kRecall =
    "\"numpad_period <digits> numpad_period\": {\"command\": \"marker.recall\"}";

KeyChord chord(const std::string& spec) {
    KeyChord c;
    std::string why;
    KeyMap::parse_chord(spec, c, why);
    return c;
}

// Loads `bindings`; on failure returns the error, on success "".
std::string load_error(const std::string& bindings, KeyMap* out = nullptr) {
    KeyMap map;
    std::string error;
    if (KeyMap::load_string(profile(bindings), "t.json", map, error)) {
        if (out != nullptr) *out = map;
        return "";
    }
    return error;
}

bool contains(const std::string& s, const std::string& part) {
    return s.find(part) != std::string::npos;
}

// Every refusal names the file, the line, the key and why, and applies nothing.
void expect_refused(const std::string& bindings, const std::string& key, int line,
                    const std::string& reason) {
    KeyMap map;
    map = KeyMap::built_in_default();
    const std::size_t before = map.bindings().size();
    std::string error;
    const bool ok = KeyMap::load_string(profile(bindings), "t.json", map, error);
    CHECK(!ok);
    CHECK(map.bindings().size() == before);
    CHECK(map.sequences().empty());
    const std::string at = "t.json:" + std::to_string(line) + ": key \"" + key + "\"";
    if (!contains(error, at) || !contains(error, reason)) {
        std::fprintf(stderr, "FAIL want [%s] and [%s], got: %s\n", at.c_str(), reason.c_str(),
                     error.c_str());
        ++failures;
    }
}

void grammar_loads() {
    KeyMap map;
    CHECK(load_error(std::string(kRecall) +
                         ",\n\"ctrl+x ctrl+s\": \"app.save\",\n\"tab\": "
                         "\"edit.cursor_next_clip_boundary\",\n\"ctrl+tab\": "
                         "\"edit.cursor_prev_clip_boundary\"",
                     &map) == "");
    CHECK(map.sequences().size() == 2);
    CHECK(map.bindings().size() == 2);
    CHECK(map.sequences()[0].steps.size() == 3);
    CHECK(is_digits_step(map.sequences()[0].steps[1]));
    CHECK(map.sequences()[0].binding.command == "marker.recall");
    CHECK(map.sequences()[0].binding.chord == chord("numpad_period"));
    // A sequence is not a single chord: resolve() does not see it.
    CHECK(map.resolve(chord("numpad_period")) == nullptr);
}

void load_errors() {
    expect_refused(std::string("\"numpad_period\": \"marker.add\",\n") + kRecall,
                   "numpad_period <digits> numpad_period", 5, "bound on its own");
    // The parser keeps one member per key, so a duplicate is two spellings.
    expect_refused("\"ctrl+x ctrl+s\": \"app.save\",\n\"ctrl+x control+s\": \"app.save\"",
                   "ctrl+x control+s", 5, "same sequence");
    expect_refused("\"ctrl+x ctrl+s\": \"app.save\",\n\"ctrl+x ctrl+s ctrl+q\": \"app.quit\"",
                   "ctrl+x ctrl+s ctrl+q", 5, "starts the other");
    expect_refused("\"<digits> numpad_period\": {\"command\": \"marker.recall\"}",
                   "<digits> numpad_period", 4, "cannot start");
    expect_refused("\"numpad_period <digits>\": {\"command\": \"marker.recall\"}",
                   "numpad_period <digits>", 4, "cannot end");
    expect_refused(
        "\"numpad_period <digits> numpad_plus <digits> numpad_period\": "
        "{\"command\": \"marker.recall\"}",
        "numpad_period <digits> numpad_plus <digits> numpad_period", 4, "only once");
    expect_refused("\"numpad_period <digits> numpad_1\": {\"command\": \"marker.recall\"}",
                   "numpad_period <digits> numpad_1", 4, "keypad digit");
    expect_refused("\"numpad_period  numpad_period\": \"app.save\"",
                   "numpad_period  numpad_period", 4, "exactly one space");
    expect_refused("\"numpad_period <digits> numpad_period\": \"app.save\"",
                   "numpad_period <digits> numpad_period", 4, "does not take an argument");
    expect_refused(
        "\"numpad_period <digits> numpad_period\": "
        "{\"command\": \"marker.recall\", \"argument\": \"3\"}",
        "numpad_period <digits> numpad_period", 4, "cannot give one");
    expect_refused("\"numpad_period nokey\": \"app.save\"", "numpad_period nokey", 4,
                   "\"nokey\"");
    expect_refused("\"numpad_period numpad_period\": \"no.such.command\"",
                   "numpad_period numpad_period", 4, "unknown command");
}

KeyMap recall_map() {
    KeyMap map;
    CHECK(load_error(std::string(kRecall) + ",\n\"x\": \"edit.cut\"", &map) == "");
    return map;
}

SequenceMatcher::Result feed_all(SequenceMatcher& m, const std::vector<std::string>& keys) {
    SequenceMatcher::Result r;
    for (const auto& k : keys) r = m.feed(chord(k));
    return r;
}

void matcher_captures_digits() {
    const KeyMap map = recall_map();
    SequenceMatcher m(map);
    CHECK(m.feed(chord("numpad_period")).state == SequenceMatcher::State::Pending);
    CHECK(m.feed(chord("numpad_1")).state == SequenceMatcher::State::Pending);
    CHECK(m.feed(chord("numpad_2")).state == SequenceMatcher::State::Pending);
    CHECK(m.pending_digits() == "12");
    CHECK(m.pending_text() == "numpad_period 12");
    const auto r = m.feed(chord("numpad_period"));
    CHECK(r.state == SequenceMatcher::State::Matched);
    CHECK(r.binding != nullptr && r.binding->binding.command == "marker.recall");
    CHECK(r.argument == "12");
    CHECK(!m.pending());
    CHECK(m.pending_text().empty());

    // Leading zeros are kept as typed; the command reads "007" as 7.
    CHECK(feed_all(m, {"numpad_period", "numpad_0", "numpad_0", "numpad_7", "numpad_period"})
              .argument == "007");
    // No digits at all is not a number: the second period cannot end it,
    const auto empty = feed_all(m, {"numpad_period", "numpad_period"});
    // The breaking period is re-fed and opens a new recall.
    CHECK(empty.state == SequenceMatcher::State::Pending && empty.abandoned);
    m.cancel();
}

void matcher_cancels() {
    const KeyMap map = recall_map();
    SequenceMatcher m(map);
    // Any other key ends the sequence and is handed back as itself.
    const auto x = feed_all(m, {"numpad_period", "numpad_1", "x"});
    CHECK(x.state == SequenceMatcher::State::Cancelled);
    CHECK(x.replay);
    CHECK(!m.pending());
    // Escape ends it and is swallowed.
    const auto esc = feed_all(m, {"numpad_period", "numpad_1", "escape"});
    CHECK(esc.state == SequenceMatcher::State::Cancelled);
    CHECK(!esc.replay);
    // Escape with nothing open is an ordinary key.
    CHECK(m.feed(chord("escape")).state == SequenceMatcher::State::NotStarted);
    // cancel() from the router (focus moved to a text field).
    m.feed(chord("numpad_period"));
    m.cancel();
    CHECK(!m.pending());
}

void digits_outside_a_sequence_are_ordinary() {
    const KeyMap map = recall_map();
    SequenceMatcher m(map);
    CHECK(m.feed(chord("numpad_1")).state == SequenceMatcher::State::NotStarted);
    CHECK(m.feed(chord("x")).state == SequenceMatcher::State::NotStarted);
    CHECK(!m.pending());
    CHECK(m.pending_digits().empty());
}

// The fake: load, match and dispatch, end to end, with no window.
void fake_dispatches_the_commands() {
    const KeyMap map = recall_map();
    CommandRegistry registry;
    std::vector<fake::NavigationCall> calls;
    CHECK(fake::install_navigation_commands(registry, calls));
    SequenceMatcher m(map);
    const auto r = feed_all(m, {"numpad_period", "numpad_3", "numpad_period"});
    CHECK(r.state == SequenceMatcher::State::Matched);
    if (r.binding == nullptr) return;
    CommandContext ctx = r.binding->binding.ctx;
    ctx.argument = r.argument;
    CHECK(registry.dispatch(r.binding->binding.command, ctx) == DispatchResult::Ok);
    CHECK(registry.dispatch("edit.cursor_next_clip_boundary", {}) == DispatchResult::Ok);
    CHECK(registry.dispatch("edit.cursor_prev_clip_boundary", {}) == DispatchResult::Ok);
    CHECK(calls.size() == 3);
    CHECK(calls.size() == 3 && calls[0].command == "marker.recall" && calls[0].argument == "3");
    CHECK(calls.size() == 3 && calls[2].command == "edit.cursor_prev_clip_boundary");
}

void commands_are_interface_domain() {
    for (const char* id : {"marker.recall", "edit.cursor_next_clip_boundary",
                           "edit.cursor_prev_clip_boundary"}) {
        const CommandSpec* spec = find_command(id);
        CHECK(spec != nullptr);
        if (spec == nullptr) continue;
        CHECK(spec->domain == CommandDomain::Interface);
        CHECK(!is_engine_command(id));
    }
    CHECK(find_command("marker.recall") && find_command("marker.recall")->takes_argument);
}

void breaking_chord_may_begin_another_sequence() {
    KeyMap map;
    CHECK(load_error(std::string(kRecall) +
                         ",\n\"numpad_enter numpad_enter\": {\"command\": \"edit.cursor_next_clip_boundary\"}",
                     &map) == "");
    SequenceMatcher m(map);
    const auto r = feed_all(m, {"numpad_period", "numpad_1", "numpad_enter"});
    CHECK(r.state == SequenceMatcher::State::Pending);
    CHECK(r.abandoned);
    CHECK(feed_all(m, {"numpad_enter"}).state == SequenceMatcher::State::Matched);
}

void digits_conflicts_with_a_literal_keypad_step() {
    KeyMap map;
    const std::string error = load_error(
        std::string(kRecall) +
            ",\n\"numpad_period numpad_1 numpad_period\": {\"command\": \"app.save\"}",
        &map);
    CHECK(contains(error, "same sequence"));
}

}  // namespace

int main() {
    grammar_loads();
    load_errors();
    matcher_captures_digits();
    matcher_cancels();
    breaking_chord_may_begin_another_sequence();
    digits_conflicts_with_a_literal_keypad_step();
    digits_outside_a_sequence_are_ordinary();
    fake_dispatches_the_commands();
    commands_are_interface_domain();
    if (failures != 0) {
        std::fprintf(stderr, "%d failure(s)\n", failures);
        return 1;
    }
    std::printf("key sequences: ok\n");
    return 0;
}
