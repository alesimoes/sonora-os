// SPDX-License-Identifier: GPL-3.0-or-later
//
// The timeline's keys as the window runs them: moving the playhead while the
// engine has no rewind of its own, half speed that gives the speed back,
// zoom presets, a refused edit held where it is read, and the Warp panel's
// controller, which proposes moves and sends nothing by itself.
#include <QGuiApplication>
#include <QSignalSpy>
#include <cmath>

#include "multi_clip_rig.h"
#include "peak_source.h"
#include "session_model.h"
#include "sonora/api/elastic.h"
#include "sonora/command.h"
#include "warp_controller.h"

namespace {

// Clicks 5 ms long at the source frames given; silence elsewhere.
class ClickPeaks final : public PeakSource {
public:
    std::vector<Frames> clicks;
    void peaks(Id, uint16_t, Frames first, double fpb, int count, PeakPair* out) const override {
        for (int i = 0; i < count; ++i) {
            const double from = static_cast<double>(first) + i * fpb, to = from + fpb;
            out[i] = {};
            for (const Frames c : clicks) {
                if (to > static_cast<double>(c) && from < static_cast<double>(c + 240)) {
                    out[i] = {-0.8f, 0.8f};
                }
            }
        }
    }
};

struct Window {
    Rig r;
    ClickPeaks peaks;
    SessionModel session{r.doc, peaks, true};
    CommandRegistry local;
    TransportSnapshot now;
    std::vector<Frames> located;
    std::vector<std::string> sent;
    double speed = 1.0;
    std::string why;
    Window() {
        session.installCommands(local);
        c().set_viewport(1000, 700);
        c().set_locator([this](Frames f) { located.push_back(f); });
        session.setTransportReader([this](TransportSnapshot& out) {
            out = now;
            return true;
        });
        session.setCommandSender([this](const QString& command, const QString& argument) {
            sent.push_back((command + " " + argument).trimmed().toStdString());
            if (command == QStringLiteral("transport.varispeed")) speed = argument.toDouble();
        });
        session.setSpeedReader([this]() { return speed; });
    }
    EditController& c() { return session.controller(); }
    bool run(const char* id, const char* argument = "") {
        CommandContext ctx;
        ctx.argument = argument;
        why.clear();
        return local.dispatch(id, ctx, why) == DispatchResult::Ok;
    }
    void tick(TransportMode m) {
        now.state = m;
        session.onTransport(now, true);
    }
};

int test_transport_moves() {
    Window w;
    w.c().select_track(0);
    w.c().set_insertion(2 * kBar);
    CHECK(w.run("transport.rewind") && w.located.back() == kBar);
    CHECK(w.run("transport.fast_forward") && w.located.back() == 2 * kBar);
    CHECK(w.c().selection().insertion == 2 * kBar);
    CHECK(w.run("transport.go_to_end") && w.located.back() == w.c().session_end());
    // Rolling, from where it plays; recording, never.
    w.now.state = TransportMode::Rolling;
    w.now.playhead_frames = 3 * kBar;
    CHECK(w.run("transport.rewind") && w.located.back() == 2 * kBar);
    w.now.state = TransportMode::Recording;
    const std::size_t before = w.located.size();
    CHECK(!w.run("transport.go_to_end") && w.why.find("stop recording") != std::string::npos);
    CHECK(w.located.size() == before);
    return 0;
}

int test_half_speed_gives_the_speed_back() {
    Window w;
    w.speed = 1.25;
    CHECK(w.run("transport.play_half_speed"));
    CHECK((w.sent == std::vector<std::string>{"transport.varispeed 0.500000", "transport.play"}));
    w.tick(TransportMode::Stopped);   // not rolling yet: the speed stays
    CHECK(w.speed == 0.5);
    w.tick(TransportMode::Rolling);
    CHECK(w.speed == 0.5);
    w.tick(TransportMode::Stopped);
    CHECK(w.speed == 1.25);
    // Rolling, the same key stops.
    w.tick(TransportMode::Rolling);
    CHECK(w.run("transport.play_half_speed") && w.sent.back() == "transport.toggle_play");
    return 0;
}

int test_zoom_presets_and_held_refusal() {
    Window w;
    const double shown = w.c().view().fpp;
    CHECK(w.run("zoom.preset", "2 store"));
    CHECK(w.run("zoom.preset", "5") && w.c().view().fpp != shown);
    CHECK(w.run("zoom.preset", "2"));
    CHECK(std::abs(w.c().view().fpp - shown) < shown * 1e-6);
    CHECK(!w.run("zoom.preset", "9") && !w.run("zoom.preset") && !w.run("zoom.preset", "2 keep"));

    QSignalSpy held(&w.session, &SessionModel::heldNotice);
    w.c().select_track(2);
    CHECK(!w.run("clip.toggle_mute") && held.size() == 1);
    CHECK(!w.run("clip.warp") && held.size() == 2);
    return 0;
}

// Clip 20 is played against clip 10. They read the same file from other
// places, so each hears all four clicks: relative to the bar, clip 10 has
// 24000, 34000, 48000 and 58960, clip 20 has 14000, 24000, 38000 and 48960.
// Two of clip 20's have nothing near, one is on time, one is 20 ms late.
int test_warp_proposes_and_waits() {
    Window w;
    w.peaks.clicks = {origin_of(10) + 24000, origin_of(10) + 48000, origin_of(20) + 24000,
                      origin_of(20) + 48960};
    const std::vector<std::string> caps = {api::kCapabilityElastic};
    std::vector<std::string> elastic;
    w.c().set_stretch_link(
        [&elastic](const std::string& command, const std::string& argument) {
            elastic.push_back(command + " " + argument);
        },
        [&caps]() { return &caps; });
    CHECK(w.c().select_region(20));
    QSignalSpy asked(&w.session, &SessionModel::warpRequested);
    CHECK(w.run("clip.warp") && asked.size() == 1);
    auto* warp = qobject_cast<WarpController*>(w.session.warp());
    CHECK(warp != nullptr && warp->available());
    CHECK(warp->references().size() >= 4);
    CHECK(warp->findHits(warp->references().front(), 10, 100).isEmpty());
    const QVariantList moves = warp->proposals();
    CHECK(moves.size() == 1 && moves[0].toMap()["accepted"].toBool());
    CHECK(elastic.empty() && w.r.depth() == 0);   // shown, not done

    const QString words = warp->followList()["words"].toString();
    CHECK(words.split(QLatin1Char(',')).size() == 5);   // four hits and the end
    CHECK(words.contains(QStringLiteral("48960:48000")));
    CHECK(words.endsWith(QStringLiteral("96000:96000")));
    const QStringList kept = words.section(QLatin1Char(','), 0, 0).split(QLatin1Char(':'));
    CHECK(kept.size() == 2 && kept[0] == kept[1]);
    CHECK(w.run("tempo.edit", qPrintable(QStringLiteral("elastic warp ") + words)));
    CHECK(elastic.size() == 1 && elastic[0].rfind("audio.elastic 20 ", 0) == 0);

    warp->setAccepted(0, false);
    CHECK(warp->followList()["words"].toString().isEmpty());
    CHECK(!warp->followList()["problem"].toString().isEmpty());

    // By hand: the first marker holds the clip's end too.
    w.c().set_insertion(kBar + 48960);
    CHECK(warp->addMarkerAtCursor().isEmpty() && warp->markers().size() == 2);
    CHECK(warp->moveMarker(0, -20).isEmpty());
    CHECK(warp->warpList() == QStringLiteral("48960:48000,96000:96000"));

    // The clip moved under the open panel: refused, never warped on old frames.
    CHECK(w.c().select_region(20) && w.c().nudge(1, w.why));
    CHECK(!warp->findHits(warp->references().front(), 10, 100).isEmpty());
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    for (int (*test)() : {test_transport_moves, test_half_speed_gives_the_speed_back,
                          test_zoom_presets_and_held_refusal, test_warp_proposes_and_waits}) {
        if (test() != 0) return 1;
    }
    std::printf("ui timeline commands: ok\n");
    return 0;
}
