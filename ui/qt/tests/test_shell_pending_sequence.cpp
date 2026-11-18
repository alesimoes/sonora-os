// SPDX-License-Identifier: GPL-3.0-or-later
//
// The text of an open key sequence stays on the status line past the usual
// hold, because the matcher has no timeout (ADR-0295 section 6), and clears
// when the sequence ends. The hold is set to 0 instead of waiting.
#include <QGuiApplication>
#include <cstdio>
#include <string>

#include "key_router.h"
#include "qt_keys.h"
#include "recording_adapter.h"
#include "shell_model.h"
#include "sonora/api/fake_engine.h"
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

KeyChord chord(const std::string& spec) {
    KeyChord c;
    std::string why;
    KeyMap::parse_chord(spec, c, why);
    return c;
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    KeyMap map;
    std::string err;
    CHECK(KeyMap::load_string(
        R"({"name": "t", "bindings": {
"numpad_period <digits> numpad_period": {"command": "marker.recall"}}})",
        "t", map, err));
    test::RecordingAdapter engine(2, api::testing::FakeEngine::engine_commands());
    std::vector<fake::NavigationCall> calls;
    KeyRouter router(map, engine.info().implemented_commands,
                     [&engine](const std::string& c, const CommandContext& ctx) {
                         return engine.send(c, ctx);
                     });
    CHECK(fake::install_navigation_commands(router.local(), calls));
    router.prepare(qt_device_chords(true));
    ShellModel model(engine, router);
    model.setStatusHoldNs(0);

    model.routeChord(chord("numpad_period"));
    model.routeChord(chord("numpad_1"));
    CHECK(model.statusText() == "Recall: 1_");
    // The hold has run out; the sequence is still open, so the text stays.
    model.tick();
    model.tick();
    CHECK(model.statusText() == "Recall: 1_");

    model.routeChord(chord("escape"));
    CHECK(model.statusText() == "Recall cancelled");
    model.tick();
    CHECK(model.statusText().isEmpty());

    // A finished sequence also lets go of it.
    model.routeChord(chord("numpad_period"));
    model.routeChord(chord("numpad_2"));
    model.routeChord(chord("numpad_period"));
    CHECK(calls.size() == 1 && calls[0].argument == "2");
    model.tick();
    CHECK(model.statusText().isEmpty());
    return 0;
}
