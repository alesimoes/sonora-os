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

    // A slow fall is not swallowed: the bar is repainted once it has moved
    // half a pixel from what was drawn, not from the previous tick.
    {
        MeterItem m;
        m.setHeight(300);
        m.feedDb(-6.0, 1.0 / 60.0);
        const uint64_t before = m.repaints();
        for (int i = 0; i < 600; ++i) m.feedDb(-200.0, 1.0 / 60.0);
        CHECK(m.repaints() - before >= 10);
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
