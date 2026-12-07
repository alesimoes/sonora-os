// SPDX-License-Identifier: GPL-3.0-or-later
//
// The track limit as main() wires it (link_engine_tracks): the engine's
// capacity, not its capture inputs (ADR-0271). An 8-input engine with room
// for 128 tracks takes a ninth; a session at the capacity is still refused.
#include <QGuiApplication>
#include <cstdio>
#include <string>

#include "engine_tracks_link.h"
#include "key_router.h"
#include "peak_source.h"
#include "recording_adapter.h"
#include "session_model.h"
#include "shell_model.h"
#include "timeline_document.h"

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

constexpr uint32_t kRate = 48000;
constexpr uint32_t kInputs = 8;
constexpr uint32_t kCapacity = 128;

// One track.new on a session of `tracks` tracks.
int add_one_track(uint32_t tracks, bool accepted) {
    test::RecordingAdapter engine(kCapacity);
    engine.set_input_count(kInputs);
    ModelDocument doc(make_empty_session(tracks, kRate));
    SyntheticPeakSource peaks(kRate, 120.0);
    SessionModel session(doc, peaks, true);
    KeyRouter router(KeyMap::built_in_default(), engine.info().implemented_commands,
                     [&engine](const std::string& c, const CommandContext& ctx) {
                         return engine.send(c, ctx);
                     });
    session.installCommands(router.local());
    ShellModel shell(engine, router);
    link_engine_tracks(shell, session, engine);
    // Not alive means no limit, which would pass for the wrong reason.
    shell.tick();
    CHECK(shell.engineAlive());
    CHECK(shell.trackCount() == static_cast<int>(kInputs));

    CommandContext ctx;
    ctx.argument = "1";
    std::string why;
    const DispatchResult result = router.local().dispatch("track.new", ctx, why);
    if (accepted) {
        CHECK(result == DispatchResult::Ok);
        CHECK(doc.snapshot().edit->tracks.size() == tracks + 1);
    } else {
        CHECK(result == DispatchResult::Failed);
        CHECK(why.find("started with 128 tracks") != std::string::npos);
        CHECK(doc.snapshot().edit->tracks.size() == tracks);
    }
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    if (add_one_track(kInputs, true) != 0) return 1;
    if (add_one_track(kCapacity, false) != 0) return 1;
    std::printf("ui_engine_track_capacity: all passed\n");
    return 0;
}
