// SPDX-License-Identifier: GPL-3.0-or-later
//
// A meter at rest asks for no frame (ADR-0365). Counted by events, never by
// waiting: the tick feeds every meter 60 times a second, and an unconditional
// update() made the idle window repaint at 62 fps.
#include <QGuiApplication>
#include <cmath>
#include <cstdio>
#include <memory>
#include <vector>

#include "key_router.h"
#include "meter_item.h"
#include "recording_adapter.h"
#include "shell_model.h"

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
constexpr int kTracks = 40;
constexpr int kTicks = 1200;  // 20 s at 60 Hz
}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);

    // 40 stable-silence meters through the real tick: one frame each for the
    // first sight of data, then none for 20 s.
    {
        KeyMap map;
        test::RecordingAdapter engine{kTracks};
        KeyRouter router{map, engine.info().implemented_commands,
                         [](const std::string&, const CommandContext&) { return 0ull; }};
        ShellModel shell{engine, router};
        shell.setMeterPoint(MeterPoint::Post);
        std::vector<std::unique_ptr<MeterItem>> meters;
        for (int i = 0; i < kTracks; ++i) {
            meters.push_back(std::make_unique<MeterItem>());
            meters.back()->setChannel(i);
            meters.back()->setHeight(300);
            shell.attachMeter(meters.back().get());
        }
        shell.tick();  // the first sight of data is a frame
        uint64_t first = 0;
        for (const auto& m : meters) {
            CHECK(m->ballistics().has_data);
            first += m->repaints();
        }
        for (int t = 0; t < kTicks; ++t) shell.tick();
        uint64_t total = 0;
        for (const auto& m : meters) total += m->repaints();
        CHECK(total == first);
    }

    // A steady tone holds one frame; a level that moves keeps repainting.
    {
        MeterItem m;
        m.setHeight(300);
        m.feedDb(-20.0, 1.0 / 60.0);
        const uint64_t before = m.repaints();
        for (int i = 0; i < kTicks; ++i) m.feedDb(-20.0, 1.0 / 60.0);
        CHECK(m.repaints() == before);
        for (int i = 0; i < 120; ++i) m.feedDb(i % 2 ? -6.0 : -30.0, 1.0 / 60.0);
        CHECK(m.repaints() - before >= 100);
    }

    // A slow fall is not swallowed, and the invariant holds after every feed:
    // what is drawn is within half a pixel of the truth, bar and hold. Near
    // -50 to -60 dB a tick moves the bar about a third of a pixel, so a
    // per-tick comparison would never repaint while this one does.
    {
        MeterItem m;
        m.setHeight(300);
        m.feedDb(-50.0, 1.0 / 60.0);
        const uint64_t before = m.repaints();
        for (int i = 0; i < 400; ++i) {
            m.feedDb(-200.0, 1.0 / 60.0);
            const MeterBallistics& d = m.drawn();
            const MeterBallistics& t = m.ballistics();
            CHECK(std::fabs(meter_y_of_db(d.bar_db, 300) - meter_y_of_db(t.bar_db, 300)) < 0.5f);
            if (t.hold_db > kMeterFloorDb) {
                CHECK(std::fabs(meter_y_of_db(d.hold_db, 300) - meter_y_of_db(t.hold_db, 300)) < 0.5f);
            }
        }
        CHECK(m.repaints() - before >= 5);
    }

    // The pure decision, no Qt: bar, hold, over and data state; and the
    // threshold is half a device pixel.
    {
        MeterBallistics a;
        a.has_data = true;
        a.bar_db = -30.0f;
        a.hold_db = -30.0f;
        MeterBallistics b = a;
        CHECK(!meter_visibly_differs(a, b, 300));
        b.over = true;
        CHECK(meter_visibly_differs(a, b, 300));
        b = a;
        b.has_data = false;
        CHECK(meter_visibly_differs(a, b, 300));
        b = a;
        b.bar_db = -29.0f;
        CHECK(meter_visibly_differs(a, b, 300));
        b.bar_db = -29.99f;
        CHECK(!meter_visibly_differs(a, b, 300));
        b = a;
        b.hold_db = -20.0f;
        CHECK(meter_visibly_differs(a, b, 300));
        b.hold_db = -80.0f;  // under the floor the marker is not drawn
        CHECK(meter_visibly_differs(a, b, 300));
        MeterBallistics c = a, d = a;
        c.hold_db = -80.0f;
        d.hold_db = -90.0f;
        CHECK(!meter_visibly_differs(c, d, 300));
        // A move between a quarter and half a pixel: not drawn at 1x, drawn at 2x.
        b = a;
        b.bar_db = -29.94f;
        const float px = std::fabs(meter_y_of_db(a.bar_db, 300) - meter_y_of_db(b.bar_db, 300));
        CHECK(px > 0.25f && px < 0.5f);
        CHECK(!meter_visibly_differs(a, b, 300, 1.0f));
        CHECK(meter_visibly_differs(a, b, 300, 2.0f));
    }

    // Clearing the over latch and losing data are visible and always repaint.
    {
        MeterItem m;
        m.setHeight(300);
        m.feedDb(0.0, 1.0 / 60.0);
        const uint64_t a = m.repaints();
        m.clearOver();
        CHECK(m.repaints() == a + 1);
        m.setNoData();
        CHECK(m.repaints() == a + 2);
    }

    std::printf("ui meter repaint: all checks passed\n");
    return 0;
}
