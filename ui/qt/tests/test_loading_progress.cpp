// SPDX-License-Identifier: GPL-3.0-or-later
//
// The splash and the loading card report real state (loading_progress.h):
// plug-ins are counted from the state block's flags, the bar never goes back,
// and the card leaves on success, on an open's failure notice and when the
// engine stays dead.
#include <cstdio>
#include <memory>

#include "loading_model.h"
#include "loading_progress.h"

using namespace sonora;
using namespace sonora::ui;

namespace {

int failures = 0;

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++failures;                                                          \
        }                                                                        \
    } while (0)

model::Insert insert(std::uint8_t slot, const char* name, bool active = true) {
    model::Insert in;
    in.slot = slot;
    in.plugin.name = name;
    in.active = active;
    return in;
}

void counts_from_flags() {
    auto track = std::make_shared<model::TrackEdit>();
    track->inserts = {insert(0, "AS Echo"), insert(1, "AS Tape"), insert(2, "Off", false)};
    model::EditState edit;
    edit.tracks = {track};
    edit.master_inserts = {insert(0, "AS Loudness")};
    EngineFrame frame;
    frame.tracks.resize(1);
    frame.tracks[0].inserts[0].flags = kSlotPresent | kSlotActive | kSlotRunning;
    frame.tracks[0].inserts[1].flags = kSlotPresent | kSlotActive | kSlotRestarting;

    PluginLoad load = count_plugin_load(edit, frame);
    CHECK(load.total == 3);
    CHECK(load.done == 1);
    CHECK(load.waiting == "AS Tape");

    // A plug-in that cannot run has answered: the card must not wait for it.
    frame.tracks[0].inserts[1].flags = kSlotPresent | kSlotActive | kSlotFaulted;
    frame.master.inserts[0].flags = kSlotPresent | kSlotActive | kSlotMissing;
    load = count_plugin_load(edit, frame);
    CHECK(load.done == 3);
    CHECK(load.waiting.empty());
}

LoadFacts loading(int done, int total) {
    LoadFacts f;
    f.synced = true;
    f.plugins = {total, done, "AS Echo"};
    return f;
}

void stages_and_bar() {
    LoadingProgress p;
    p.begin(LoadingProgress::Reason::Startup);
    CHECK(p.shown());

    LoadFacts f;
    p.step(f, true);
    CHECK(p.stage() == LoadingProgress::Stage::Session);
    f.synced = true;
    f.scanning = true;
    p.step(f, true);
    CHECK(p.text() == "Scanning plug-ins");

    p.step(loading(2, 12), true);
    CHECK(p.text() == "Loading plug-ins 3 of 12: AS Echo");
    const double at = p.fraction();
    p.step(loading(2, 12), true);
    CHECK(p.fraction() == at);   // no clock moves it
    p.step(loading(6, 12), true);
    CHECK(p.fraction() > at);
    const double high = p.fraction();
    p.step(loading(0, 12), true);
    CHECK(p.fraction() == high);

    p.step(loading(12, 12), true);
    CHECK(p.active());
    p.step(loading(12, 12), true);
    CHECK(!p.active());
}

void an_open_shows_only_when_slow() {
    LoadingProgress p;
    p.begin(LoadingProgress::Reason::Open);
    for (int i = 1; i < LoadingProgress::kOpenShownAfterFrames; ++i) {
        p.step(loading(0, 1), true);
        CHECK(!p.shown());
    }
    p.step(loading(0, 1), true);
    CHECK(p.shown());
}

void a_dead_engine_ends_it() {
    LoadingProgress p;
    p.begin(LoadingProgress::Reason::Startup);
    for (int i = 1; i < LoadingProgress::kDeadFrames; ++i) p.step(LoadFacts{}, false);
    CHECK(p.active());
    p.step(LoadFacts{}, false);
    CHECK(!p.active());
}

void a_failed_open_ends_it() {
    LoadingModel m(QStringLiteral("Sonora"), QStringLiteral("0"), [](const EngineFrame&) { return LoadFacts{}; });
    m.startup();
    CHECK(m.busy());
    m.onOpenNotice(QString());   // an open that started clears the old notice
    CHECK(m.busy());
    m.onOpenNotice(QStringLiteral("x.sonora was not opened: bad file"));
    CHECK(!m.busy());
}

void a_dismissed_card_stays_away_during_a_rate_switch() {
    bool pending = true;
    LoadingModel m(QStringLiteral("Sonora"), QStringLiteral("0"), [&pending](const EngineFrame&) {
        LoadFacts f;
        f.synced = true;
        f.rate_pending = pending;
        return f;
    });
    const EngineFrame frame;
    const auto frames = [&](int n, bool alive) {
        for (int i = 0; i < n; ++i) m.onFrame(frame, alive);
    };
    frames(LoadingProgress::kOpenShownAfterFrames, true);
    CHECK(m.busy());
    m.dismiss();
    frames(2 * LoadingProgress::kOpenShownAfterFrames, true);
    CHECK(!m.busy());

    // The next switch is another wait, and is shown again.
    pending = false;
    frames(1, true);
    pending = true;
    frames(LoadingProgress::kOpenShownAfterFrames, true);
    CHECK(m.busy());

    // Ended by a restarting engine, not by the operator: back when it is.
    frames(LoadingProgress::kDeadFrames + 1, false);
    CHECK(!m.busy());
    frames(LoadingProgress::kOpenShownAfterFrames, true);
    CHECK(m.busy());

    m.onOpenNotice(QStringLiteral("x.sonora was not opened: no such rate"));
    frames(2 * LoadingProgress::kOpenShownAfterFrames, true);
    CHECK(!m.busy());
}

}  // namespace

int main() {
    counts_from_flags();
    stages_and_bar();
    an_open_shows_only_when_slow();
    a_dead_engine_ends_it();
    a_failed_open_ends_it();
    a_dismissed_card_stays_away_during_a_rate_switch();
    if (failures != 0) std::fprintf(stderr, "%d failure(s)\n", failures);
    return failures == 0 ? 0 : 1;
}
