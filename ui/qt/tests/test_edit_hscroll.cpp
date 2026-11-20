// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Edit timeline's horizontal view (ADR-0300): the frames the scroll bar
// reads, scrollToFrame and panBy.
#include <QGuiApplication>
#include <QTemporaryDir>
#include <cmath>
#include <cstdio>

#include "control_adapter.h"
#include "key_router.h"
#include "peak_source.h"
#include "register_types.h"
#include "replica_document.h"
#include "session_model.h"
#include "shell_model.h"
#include "sonora/api/fake_engine.h"
#include "sonora/model/operations.h"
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

struct Rig {
    api::testing::FakeEngine fake;
    ControlAdapter engine{fake};
    ReplicaDocument doc;
    SyntheticPeakSource peaks{48000, 120.0};
    SessionModel session{doc, peaks, true};
    KeyRouter router{KeyMap::built_in_default(), api::testing::FakeEngine::engine_commands(),
                     [this](const std::string& c, const CommandContext& ctx) {
                         return engine.send(c, ctx);
                     }};
    ShellModel shell{engine, router};
    QTemporaryDir dir;

    static api::testing::FakeEngine::Config config(int tracks) {
        api::testing::FakeEngine::Config c;
        c.tracks = static_cast<uint32_t>(tracks);
        return c;
    }

    explicit Rig(int tracks)
        : fake(config(tracks)),
          doc([this](const api::ModelRequest& r) { return engine.submitModel(r); },
              make_empty_session(static_cast<uint32_t>(tracks), 48000)) {
        engine.setModelSink([this](const std::vector<api::ModelUpdate>& u,
                                   const std::vector<api::CommandReply>& r) {
            if (doc.receive(u, r)) session.documentUpdated();
        });
        session.setSessionsDir(dir.path());
        session.installCommands(router.local());
        router.prepare({});
    }
    bool connect() {
        std::string error;
        if (!engine.connect(error)) return false;
        settle();
        return doc.synced();
    }
    void settle() {
        for (int i = 0; i < 8; ++i) shell.tick();
    }
};

int model_frames() {
    Rig r(2);
    CHECK(r.connect());
    SessionModel& s = r.session;
    s.setViewport(1000, 400);
    const double span = s.viewSpanFrames();
    CHECK(span > 0);
    CHECK(s.viewStartFrames() == 0);
    CHECK(s.viewContentFrames() >= s.viewStartFrames() + span);

    s.scrollToFrame(-5);
    CHECK(s.viewStartFrames() == 0);

    int notified = 0;
    QObject::connect(&s, &SessionModel::hscrollChanged, [&] { ++notified; });
    s.scrollToFrame(5000);
    CHECK(s.viewStartFrames() == 5000);
    CHECK(notified > 0);
    // Far past the end: no upper clamp, and the content grows with it.
    s.scrollToFrame(1e9);
    CHECK(s.viewStartFrames() == 1e9);
    CHECK(s.viewContentFrames() >= 1e9 + span);
    s.scrollToFrame(0);

    const double fpp = span / 1000;
    s.panBy(150, 0);
    CHECK(std::fabs(s.viewStartFrames() - 150 * fpp) < 1e-6);
    s.panBy(-1000, 0);
    CHECK(s.viewStartFrames() == 0);
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    register_types();
    if (model_frames() != 0) return 1;
    std::printf("ui edit hscroll: all checks passed\n");
    return 0;
}
