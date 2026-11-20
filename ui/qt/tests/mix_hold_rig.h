// SPDX-License-Identifier: GPL-3.0-or-later
//
// The rig the hold tests share: FakeEngine behind a ControlAdapter and a
// ReplicaDocument, the MixModel wired as main() wires it (a live sender and
// the engine's track count), and counters for what a held control sends.
#pragma once

#include <QTemporaryDir>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

#include "control_adapter.h"
#include "insert_model.h"
#include "key_router.h"
#include "mix_model.h"
#include "peak_source.h"
#include "replica_document.h"
#include "send_model.h"
#include "session_model.h"
#include "shell_model.h"
#include "sonora/api/fake_engine.h"
#include "timeline_document.h"

namespace sonora::ui::testing {

struct HoldRig {
    struct Sent {
        uint32_t track;
        api::ParamId param;
        api::Gesture gesture;
        float value;
    };
    api::testing::FakeEngine fake;
    ControlAdapter engine{fake};
    // Model operations submitted to the engine: the count the plan budgets.
    int requests = 0;
    ReplicaDocument doc;
    SyntheticPeakSource peaks{48000, 120.0};
    SessionModel session{doc, peaks, true};
    KeyRouter router{KeyMap::built_in_default(), api::testing::FakeEngine::engine_commands(),
                     [this](const std::string& c, const CommandContext& ctx) {
                         return engine.send(c, ctx);
                     }};
    ShellModel shell{engine, router};
    InsertModel inserts{doc, session};
    SendModel sends{doc, session};
    MixModel mixer;
    QTemporaryDir dir;
    std::vector<Sent> sent;
    std::vector<std::string> refused;

    static api::testing::FakeEngine::Config config(int tracks) {
        api::testing::FakeEngine::Config c;
        c.tracks = static_cast<uint32_t>(tracks);
        return c;
    }

    explicit HoldRig(int tracks)
        : fake(config(tracks)),
          doc(
              [this](const api::ModelRequest& r) {
                  ++requests;
                  return engine.submitModel(r);
              },
              make_empty_session(static_cast<uint32_t>(tracks), 48000)),
          mixer(
              session,
              [this](uint32_t t, api::ParamId p, float v, api::Gesture g) {
                  engine.send_track_param(t, p, v, g);
                  sent.push_back({t, p, g, v});
              },
              [tracks]() { return static_cast<uint32_t>(tracks); }, true) {
        engine.setModelSink([this](const std::vector<api::ModelUpdate>& u,
                                   const std::vector<api::CommandReply>& r) {
            if (doc.receive(u, r)) session.documentUpdated();
        });
        doc.on_refused = [this](const std::string& why) { refused.push_back(why); };
        session.setSessionsDir(dir.path());
        session.installCommands(router.local());
        router.setSelection([this]() { return session.selectedTrackForCommands(); });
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
    int count(uint32_t track, api::ParamId param, api::Gesture g) const {
        int n = 0;
        for (const Sent& s : sent) n += s.track == track && s.param == param && s.gesture == g;
        return n;
    }
};

}  // namespace sonora::ui::testing
