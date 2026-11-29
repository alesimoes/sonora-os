// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Track Height keys of the shipped profiles (keymaps/protools.json,
// keymaps/logic.json): each profile loads, binds a chord to track.height_up,
// track.height_down and track.height_fit (ids of their own, ADR-0351) and to
// track.height with each of the six named heights, and every argument a
// profile sends is one the command takes. A key that named
// a height the command refuses would be a key that only ever complains.
#include <QCoreApplication>
#include <cstdio>
#include <set>
#include <string>
#include <vector>

#include "sonora/command.h"
#include "sonora/keymap.h"
#include "track_view_model.h"
#include "track_views.h"

using namespace sonora;
using namespace sonora::ui;

#define CHECK(cond)                                                               \
    do {                                                                          \
        if (!(cond)) {                                                            \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            return 1;                                                             \
        }                                                                         \
    } while (0)

namespace {

const std::string kDir = SONORA_KEYMAP_DIR;

struct Expected {
    const char* file;
    const char* up;
    const char* down;
    const char* preset_prefix;  // + "1".."6" for mini..extreme
    const char* fit;
};

int check(const Expected& e) {
    KeyMap map;
    std::string err;
    if (!KeyMap::load_file(kDir + "/" + e.file, map, err)) {
        std::fprintf(stderr, "FAIL %s: %s\n", e.file, err.c_str());
        return 1;
    }
    // chord, command, argument
    struct Want { std::string chord, command, argument; };
    std::vector<Want> want = {{e.up, "track.height_up", ""}, {e.down, "track.height_down", ""},
                              {e.fit, "track.height_fit", ""}};
    int n = 1;
    for (TrackHeight h : kTrackHeights)
        want.push_back({std::string(e.preset_prefix) + std::to_string(n++), "track.height", track_height_name(h)});

    // The command as the interface installs it, over three tracks, two selected.
    FakeTrackViewStore store;
    TrackViewModel model(store, {[] { return std::string("s"); },
                                 [] { return 3; },
                                 [](int i) { return std::uint64_t(10 + i); },
                                 [](int i) { return "T" + std::to_string(i); },
                                 [](int) { return false; },
                                 [] { return std::vector<int>{0, 1}; },
                                 [] { return 64.0; },
                                 [] { return 640.0; }});
    CommandRegistry local;
    model.installCommands(local);

    std::set<std::string> seen;
    for (const Want& w : want) {
        const std::string& chord = w.chord;
        const std::string& argument = w.argument;
        const Binding* b = map.resolve(chord);
        if (b == nullptr || b->command != w.command || b->ctx.argument != argument) {
            std::fprintf(stderr, "FAIL %s: %s is not %s %s\n", e.file, chord.c_str(), w.command.c_str(),
                         argument.c_str());
            return 1;
        }
        // A key acts on the selection: it carries no track of its own.
        CHECK(!b->ctx.has_target());
        seen.insert(w.command + " " + argument);
        // From medium, every argument does something; then back to medium.
        std::string why;
        CHECK(model.setHeights({0, 1}, "medium", why));
        CHECK(local.dispatch(w.command, b->ctx) == DispatchResult::Ok);
        CHECK(model.heightOf(0) != QStringLiteral("medium") || argument == "medium");
        // The track outside the selection is never touched by a key.
        CHECK(model.heightOf(2) == QStringLiteral("medium"));
    }
    CHECK(seen.size() == 9);
    // No profile binds an argument the command does not take.
    for (const Binding& b : map.bindings()) {
        if (b.command.rfind("track.height", 0) != 0) continue;
        CHECK(seen.count(b.command + " " + b.ctx.argument) == 1);
    }
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    QCoreApplication app(argc, argv);
    if (check({"protools.json", "cmd+up", "cmd+down", "cmd+", "cmd+0"})) return 1;
    if (check({"logic.json", "ctrl+alt+cmd+down", "ctrl+alt+cmd+up", "ctrl+alt+cmd+", "ctrl+alt+cmd+0"})) return 1;
    std::printf("track height keymap: ok\n");
    return 0;
}
