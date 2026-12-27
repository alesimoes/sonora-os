// SPDX-License-Identifier: GPL-3.0-or-later
//
// Mix Balance's pre-fader renders over FakeEngine's wire (ADR-0315,
// amendment 2026-12-08): the host's renderer sends one mix.bounce with
// tap=prefader per track, collects each file, and its Bounce events never
// reach the Bounce window (which would otherwise show a bounce running and a
// held Done for scratch files). An operator's own bounce is still the Bounce
// window's, and an engine without the capability gets no renderer, with the
// reason the window holds.
#include <QGuiApplication>
#include <algorithm>
#include <cstdio>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "control_adapter.h"
#include "key_router.h"
#include "mix_balance_bounce_host.h"
#include "qt_keys.h"
#include "shell_model.h"
#include "sonora/api/bounce.h"
#include "sonora/api/fake_engine.h"

using namespace sonora;
using namespace sonora::ui;
using ui_mix_balance::TrackRenderer;

#define CHECK(cond)                                                      \
    do {                                                                 \
        if (!(cond)) {                                                   \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, \
                         #cond);                                         \
            return 1;                                                    \
        }                                                                \
    } while (0)

namespace {

// The shell over the fake, connected first, as the about window's test builds it.
struct Rig {
    api::testing::FakeEngine fake;
    ControlAdapter engine;
    std::unique_ptr<KeyRouter> router;
    std::unique_ptr<ShellModel> shell_;
    bool connected = false;

    explicit Rig(const api::testing::FakeEngine::Config& cfg) : fake(cfg), engine(fake) {
        std::string err;
        connected = engine.connect(err);
        router = std::make_unique<KeyRouter>(KeyMap{}, engine.info().implemented_commands,
                                             [this](const std::string& c, const CommandContext& ctx) {
                                                 return engine.send(c, ctx);
                                             });
        router->prepare(qt_device_chords(true));
        shell_ = std::make_unique<ShellModel>(engine, *router);
    }
    ShellModel& shell() { return *shell_; }
};

api::testing::FakeEngine::Config config(bool prefader) {
    api::testing::FakeEngine::Config cfg;
    cfg.tracks = 2;
    if (!prefader) {
        auto& caps = cfg.capabilities;
        caps.erase(std::remove(caps.begin(), caps.end(), std::string(api::kCapabilityBouncePreFader)), caps.end());
    }
    return cfg;
}

int renders_stay_out_of_the_bounce_window() {
    Rig r(config(true));
    std::string err;
    CHECK(r.connected);
    r.shell().tick();
    {
        MixBalanceBounceHost host(r.engine, r.shell(), [] { return std::string("/sessions/Song"); });
        std::unique_ptr<TrackRenderer> renderer = host.make(err);
        CHECK(renderer != nullptr);
        CHECK(renderer->start({"1", "2"}, err));
        std::map<std::string, std::string> files;
        TrackRenderer::Status s = TrackRenderer::Status::Running;
        // Bounded by ticks: each one polls the fake, which answers, says
        // Running, then Done on a later poll.
        for (int i = 0; i < 40 && s == TrackRenderer::Status::Running; ++i) {
            r.shell().tick();
            CHECK(!r.shell().bounceRunning());
            s = renderer->poll(files, err);
        }
        CHECK(s == TrackRenderer::Status::Done);
        CHECK(files.size() == 2 && files.count("1") == 1 && files.count("2") == 1);
        CHECK(files["1"].rfind("/sessions/Song/Bounced Files/", 0) == 0);
        int done = 0, total = 0;
        renderer->progress(done, total);
        CHECK(done == 2 && total == 2);
    }

    // With no render of the window's under way, a bounce is the operator's.
    CommandContext ctx;
    ctx.argument = "mode=offline start=0 end=0";
    r.engine.send("mix.bounce", ctx);
    bool seen = false;
    for (int i = 0; i < 5 && !seen; ++i) {
        r.shell().tick();
        seen = r.shell().bounceRunning();
    }
    CHECK(seen);
    return 0;
}

int an_old_engine_gets_no_renderer() {
    Rig r(config(false));
    std::string err;
    CHECK(r.connected);
    r.shell().tick();
    MixBalanceBounceHost host(r.engine, r.shell(), [] { return std::string(); });
    CHECK(host.make(err) == nullptr);
    CHECK(err.find("cannot render a track before its fader") != std::string::npos);
    return 0;
}

// AS Mastering's analysis (ADR-0389 section 10): the mix as it enters an
// insert of the Master, only from an engine that says it can.
int the_mix_before_an_insert_needs_the_capability() {
    std::string err;
    {
        Rig r(config(true));
        CHECK(r.connected);
        r.shell().tick();
        MixBalanceBounceHost host(r.engine, r.shell(), [] { return std::string("/sessions/Song"); });
        CHECK(host.make_before(err) == nullptr);
        CHECK(err.find("before a plug-in of the Master") != std::string::npos);
    }
    api::testing::FakeEngine::Config cfg = config(true);
    cfg.capabilities.push_back(api::kCapabilityBounceBeforeInsert);
    Rig r(cfg);
    CHECK(r.connected);
    r.shell().tick();
    MixBalanceBounceHost host(r.engine, r.shell(), [] { return std::string("/sessions/Song"); });
    CHECK(host.make_before(err) != nullptr);
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    if (renders_stay_out_of_the_bounce_window() != 0) return 1;
    if (an_old_engine_gets_no_renderer() != 0) return 1;
    if (the_mix_before_an_insert_needs_the_capability() != 0) return 1;
    std::printf("ui_mix_balance_bounce_host: all passed\n");
    return 0;
}
