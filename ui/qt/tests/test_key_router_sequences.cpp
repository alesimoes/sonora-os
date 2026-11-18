// SPDX-License-Identifier: GPL-3.0-or-later
//
// Key sequences through the real KeyRouter (ADR-0295) with a fake handler:
// no window, no timer. Every step is a chord fed to the router.
#include <cstdio>
#include <string>
#include <vector>

#include "key_router.h"
#include "qt_keys.h"
#include "sonora/key_sequence_fake.h"
#include "sonora/keymap.h"

using namespace sonora;
using namespace sonora::ui;

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            return 1;                                                            \
        }                                                                        \
    } while (0)

namespace {

const char* kProfile = R"({
"name": "t",
"bindings": {
"numpad_period <digits> numpad_period": {"command": "marker.recall"},
"numpad_period numpad_enter x": {"command": "edit.cursor_next_clip_boundary"},
"numpad_1": {"command": "edit.cursor_prev_clip_boundary"},
"tab": {"command": "edit.cursor_next_clip_boundary"}
}
})";

KeyChord chord(const std::string& spec) {
    KeyChord c;
    std::string why;
    KeyMap::parse_chord(spec, c, why);
    return c;
}

}  // namespace

int main() {
    KeyMap map;
    std::string err;
    CHECK(KeyMap::load_string(kProfile, "t", map, err));
    std::vector<fake::NavigationCall> calls;
    KeyRouter router(map, {}, [](const std::string&, const CommandContext&) { return 0; });
    CHECK(fake::install_navigation_commands(router.local(), calls));
    router.prepare(qt_device_chords(true));

    // The digits are held by the sequence: numpad_1 does not fall through to
    // its own binding while one is open, and the status shows them.
    RouteResult r = router.route(chord("numpad_period"));
    CHECK(r.kind == RouteResult::Kind::Pending);
    r = router.route(chord("numpad_1"));
    CHECK(r.kind == RouteResult::Kind::Pending);
    CHECK(r.message == "Recall: 1_");
    r = router.route(chord("numpad_2"));
    CHECK(r.message == "Recall: 12_");
    CHECK(calls.empty());
    r = router.route(chord("numpad_period"));
    CHECK(r.kind == RouteResult::Kind::Local);
    CHECK(r.command == "marker.recall");
    CHECK(r.ctx.argument == "12");
    CHECK(calls.size() == 1 && calls[0].argument == "12");

    // Digits outside a sequence are ordinary keys.
    r = router.route(chord("numpad_1"));
    CHECK(r.command == "edit.cursor_prev_clip_boundary");
    CHECK(calls.size() == 2);

    // Escape cancels, is swallowed, and the matcher is closed afterwards.
    router.route(chord("numpad_period"));
    r = router.route(chord("escape"));
    CHECK(r.kind == RouteResult::Kind::Cancelled);
    CHECK(r.message == "Recall cancelled");
    CHECK(calls.size() == 2);
    r = router.route(chord("numpad_1"));
    CHECK(r.command == "edit.cursor_prev_clip_boundary");
    CHECK(calls.size() == 3);

    // A chord that breaks the sequence is routed again as an ordinary key,
    // and the cancellation is still said.
    router.route(chord("numpad_period"));
    router.route(chord("numpad_5"));
    r = router.route(chord("tab"));
    CHECK(r.command == "edit.cursor_next_clip_boundary");
    CHECK(r.message == "Recall cancelled");
    CHECK(calls.size() == 4);
    router.route(chord("numpad_period"));
    r = router.route(chord("q"));
    CHECK(r.kind == RouteResult::Kind::Unbound);

    // A breaking chord that begins another sequence starts it (re-fed).
    router.route(chord("numpad_period"));
    router.route(chord("numpad_period"));
    r = router.route(chord("numpad_enter"));
    CHECK(r.kind == RouteResult::Kind::Pending);
    r = router.route(chord("x"));
    CHECK(r.command == "edit.cursor_next_clip_boundary");

    // Swapping the profile closes an open sequence.
    router.route(chord("numpad_period"));
    router.setMap(map);
    r = router.route(chord("numpad_1"));
    CHECK(r.command == "edit.cursor_prev_clip_boundary");
    return 0;
}
