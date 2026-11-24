// SPDX-License-Identifier: GPL-3.0-or-later
//
// The slot.* keys on FakeEngine wired as main() wires it: the catalogue
// names them as interface commands on a track, the cursor steps A to J and
// wraps, browse / bypass / remove / editor / compare act on the slot under
// it, a refusal is held as the routing notice, and moving an insert along
// the chain is one undo step that swaps with a neighbour.
#include <QGuiApplication>
#include <QTemporaryDir>
#include <cstdio>
#include <string>
#include <vector>

#include "control_adapter.h"
#include "insert_controller.h"
#include "insert_chain_move.h"
#include "insert_model.h"
#include "insert_shortcuts.h"
#include "key_router.h"
#include "meter_feed.h"
#include "peak_source.h"
#include "recording_adapter.h"
#include "register_types.h"
#include "replica_document.h"
#include "session_model.h"
#include "shell_model.h"
#include "sonora/api/fake_engine.h"
#include "timeline_document.h"

using namespace sonora;
using namespace sonora::ui;

#define CHECK(cond)                                                      \
    do {                                                                 \
        if (!(cond)) {                                                   \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, \
                         #cond);                                         \
            return 1;                                                    \
        }                                                                \
    } while (0)

namespace {

// Catalog indices in the fake's catalog: Gain is mono, Limiter stereo.
constexpr int kGain = 0;
constexpr int kTracks = 4;

struct Rig {
    api::testing::FakeEngine fake{config()};
    ControlAdapter engine{fake};
    ReplicaDocument doc{[this](const api::ModelRequest& r) { return engine.submitModel(r); },
                        make_empty_session(kTracks, 48000)};
    SyntheticPeakSource peaks{48000, 120.0};
    SessionModel session{doc, peaks, true};
    KeyRouter router{KeyMap::built_in_default(), api::testing::FakeEngine::engine_commands(),
                     [this](const std::string& c, const CommandContext& ctx) {
                         return engine.send(c, ctx);
                     }};
    ShellModel shell{engine, router};
    InsertModel inserts{doc, session};
    InsertShortcuts keys{inserts, session};
    CommandRegistry registry;
    std::vector<std::string> refused;
    QTemporaryDir dir;

    static api::testing::FakeEngine::Config config() {
        api::testing::FakeEngine::Config c;
        c.tracks = kTracks;
        return c;
    }

    Rig() {
        session.setSessionsDir(dir.path());
        engine.setModelSink([this](const std::vector<api::ModelUpdate>& u,
                                   const std::vector<api::CommandReply>& r) {
            if (doc.receive(u, r)) session.documentUpdated();
        });
        doc.on_refused = [this](const std::string& why) { refused.push_back(why); };
        QObject::connect(&session, &SessionModel::refused,
                         [this](const QString& why) { refused.push_back(why.toStdString()); });
        ShellModel::PluginSinks sinks;
        sinks.catalog = [this](const api::PluginCatalog& c) { inserts.onCatalog(c); };
        sinks.fault = [this](uint64_t insert, const std::string& text) { inserts.onFault(insert, text); };
        sinks.frame = [this](const EngineFrame& f, bool alive) { inserts.onFrame(f, alive); };
        shell.setPluginSinks(std::move(sinks));
        session.installCommands(router.local());
        keys.installCommands(registry);
        router.prepare({});
    }

    bool connect() {
        std::string error;
        if (!engine.connect(error)) {
            std::fprintf(stderr, "connect: %s\n", error.c_str());
            return false;
        }
        settle();
        return doc.synced();
    }
    void settle() {
        for (int i = 0; i < 8; ++i) shell.tick();
    }
    InsertController& ctl() { return inserts.controller(); }
    const model::EditState& edit() { return *doc.snapshot().edit; }
};

const char* const kSlotCommands[] = {"slot.next",   "slot.previous", "slot.browse",
                                     "slot.bypass", "slot.remove",   "slot.editor",
                                     "slot.move_up", "slot.move_down", "slot.compare"};

DispatchResult press(Rig& r, const char* id, int track = 0) {
    CommandContext ctx;
    ctx.target = track;
    return r.registry.dispatch(id, ctx);
}

bool put(Rig& r, int slot) {
    std::string why;
    const bool ok = r.ctl().add(0, slot, kGain, why);
    r.settle();
    return ok;
}

model::Id at(Rig& r, int slot) { return r.ctl().slot(0, slot).insert; }

int the_catalogue_and_the_registry_agree() {
    Rig r;
    for (const char* id : kSlotCommands) {
        const CommandSpec* spec = find_command(id);
        CHECK(spec != nullptr);
        CHECK(spec->domain == CommandDomain::Interface && spec->target == CommandTarget::Track);
        CHECK(!spec->takes_argument);
        CHECK(r.registry.implemented(id));
    }
    return 0;
}

int no_strip_is_refused_and_held() {
    Rig r;
    CHECK(r.connect());
    for (const char* id : kSlotCommands) {
        CHECK(press(r, id, -1) == DispatchResult::Failed);
        CHECK(r.session.routingRefusal().contains(QStringLiteral("select a track")));
        r.session.dismissRoutingRefusal();
    }
    CHECK(r.keys.cursorTrack() == -1 && r.keys.cursorSlot() == -1);
    return 0;
}

int the_cursor_steps_and_wraps() {
    Rig r;
    CHECK(r.connect());
    CHECK(press(r, "slot.next") == DispatchResult::Ok);
    CHECK(r.keys.cursorTrack() == 0 && r.keys.cursorSlot() == 1);
    CHECK(press(r, "slot.previous") == DispatchResult::Ok);
    CHECK(press(r, "slot.previous") == DispatchResult::Ok);
    CHECK(r.keys.cursorSlot() == 9);
    CHECK(press(r, "slot.next") == DispatchResult::Ok);
    CHECK(r.keys.cursorSlot() == 0);
    // Another strip keeps the slot, so a run of keys down a mix stays on one letter.
    CHECK(press(r, "slot.next", 1) == DispatchResult::Ok);
    CHECK(r.keys.cursorTrack() == 1 && r.keys.cursorSlot() == 1);
    emit r.session.sessionOpened();
    CHECK(r.keys.cursorTrack() == -1 && r.keys.cursorSlot() == -1);
    return 0;
}

int browse_opens_the_chooser_on_the_cursor() {
    Rig r;
    CHECK(r.connect());
    CHECK(press(r, "slot.next") == DispatchResult::Ok);
    CHECK(press(r, "slot.browse") == DispatchResult::Ok);
    CHECK(r.inserts.browserOpen() && r.inserts.browserTrack() == 0);
    return 0;
}

int bypass_and_remove_act_on_the_insert_under_the_cursor() {
    Rig r;
    CHECK(r.connect());
    CHECK(put(r, 2));
    // Slot A is empty: refused, held, nothing changed.
    CHECK(press(r, "slot.bypass") == DispatchResult::Failed);
    CHECK(r.session.routingRefusal().contains(QStringLiteral("slot A")));
    CHECK(press(r, "slot.remove") == DispatchResult::Failed);
    CHECK(r.ctl().slot(0, 2).present);
    CHECK(press(r, "slot.next") == DispatchResult::Ok && press(r, "slot.next") == DispatchResult::Ok);
    CHECK(r.session.routingRefusal().isEmpty());
    CHECK(press(r, "slot.bypass") == DispatchResult::Ok);
    CHECK(r.ctl().slot(0, 2).bypass);
    CHECK(press(r, "slot.bypass") == DispatchResult::Ok);
    CHECK(!r.ctl().slot(0, 2).bypass);
    const model::Id id = at(r, 2);
    CHECK(press(r, "slot.remove") == DispatchResult::Ok);
    r.settle();
    CHECK(!r.ctl().slot(0, 2).present);
    std::string why;
    CHECK(r.session.controller().undo(why));
    r.settle();
    CHECK(at(r, 2) == id);
    return 0;
}

int editor_and_compare_open_the_panel_on_the_cursor() {
    Rig r;
    CHECK(r.connect());
    CHECK(put(r, 1));
    CHECK(press(r, "slot.editor") == DispatchResult::Failed);   // slot A is empty
    CHECK(!r.inserts.panelOpen());
    CHECK(press(r, "slot.next") == DispatchResult::Ok);
    CHECK(press(r, "slot.compare") == DispatchResult::Ok);
    CHECK(r.inserts.panelOpen() && r.inserts.panelTrack() == 0 && r.inserts.panelSlot() == 1);
    r.inserts.closePanel();
    CHECK(press(r, "slot.editor") == DispatchResult::Ok);
    CHECK(r.inserts.panelOpen() && r.inserts.panelSlot() == 1);
    return 0;
}

int moving_swaps_with_a_neighbour_in_one_undo_step() {
    Rig r;
    CHECK(r.connect());
    CHECK(put(r, 0) && put(r, 1));
    const model::Id first = at(r, 0), second = at(r, 1);
    CHECK(press(r, "slot.move_down") == DispatchResult::Ok);
    r.settle();
    CHECK(at(r, 0) == second && at(r, 1) == first);
    CHECK(r.keys.cursorSlot() == 1);
    CHECK(press(r, "slot.move_up") == DispatchResult::Ok);
    r.settle();
    CHECK(at(r, 0) == first && at(r, 1) == second && r.keys.cursorSlot() == 0);
    // The swap is a single step: one undo puts the chain back.
    CHECK(press(r, "slot.move_down") == DispatchResult::Ok);
    r.settle();
    std::string why;
    CHECK(r.session.controller().undo(why));
    r.settle();
    CHECK(at(r, 0) == first && at(r, 1) == second);
    return 0;
}

int moving_into_a_free_slot_and_the_ends() {
    Rig r;
    CHECK(r.connect());
    CHECK(put(r, 0));
    const model::Id id = at(r, 0);
    CHECK(press(r, "slot.move_up") == DispatchResult::Failed);   // already first
    CHECK(r.session.routingRefusal().contains(QStringLiteral("first")));
    CHECK(press(r, "slot.move_down") == DispatchResult::Ok);
    r.settle();
    CHECK(!r.ctl().slot(0, 0).present && at(r, 1) == id);
    CHECK(press(r, "slot.move_down") == DispatchResult::Ok);   // moves on, cursor follows
    r.settle();
    CHECK(at(r, 2) == id && r.keys.cursorSlot() == 2);
    CHECK(press(r, "slot.move_up", 0) == DispatchResult::Ok);
    r.settle();
    CHECK(at(r, 1) == id);
    // The cursor is on an empty slot after stepping off: nothing to move.
    CHECK(press(r, "slot.next") == DispatchResult::Ok);
    CHECK(press(r, "slot.move_down") == DispatchResult::Failed);
    CHECK(r.session.routingRefusal().contains(QStringLiteral("empty")));
    return 0;
}

int a_full_chain_cannot_swap_and_says_so() {
    Rig r;
    CHECK(r.connect());
    for (int s = 0; s < 10; ++s) CHECK(put(r, s));
    const model::Id first = at(r, 0);
    std::string why;
    int landed = 0;
    CHECK(!move_in_chain(r.ctl(), 0, 0, 1, landed, why));
    CHECK(why.find("full") != std::string::npos);
    CHECK(at(r, 0) == first);
    CHECK(!move_in_chain(r.ctl(), 0, 9, 1, landed, why));
    CHECK(why.find("last") != std::string::npos);
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    register_types();
    int failed = 0;
    failed += the_catalogue_and_the_registry_agree();
    failed += no_strip_is_refused_and_held();
    failed += the_cursor_steps_and_wraps();
    failed += browse_opens_the_chooser_on_the_cursor();
    failed += bypass_and_remove_act_on_the_insert_under_the_cursor();
    failed += editor_and_compare_open_the_panel_on_the_cursor();
    failed += moving_swaps_with_a_neighbour_in_one_undo_step();
    failed += moving_into_a_free_slot_and_the_ends();
    failed += a_full_chain_cannot_swap_and_says_so();
    if (failed != 0) {
        std::fprintf(stderr, "test_ui_insert_shortcuts: %d failed\n", failed);
        return 1;
    }
    std::printf("test_ui_insert_shortcuts: ok\n");
    return 0;
}
