// SPDX-License-Identifier: GPL-3.0-or-later
//
// The words and limits of the banded panel (docs/design/multiband-faceplate.md
// sections 1 and 3.1), with no window: the Hz text, a band's span, a typed
// frequency, the colour each band takes, and the third of an octave a
// crossover keeps from its neighbours.
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "band_text.h"

using namespace sonora::ui;

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            return 1;                                                            \
        }                                                                        \
    } while (0)

namespace {

int hz_text() {
    CHECK(band_hz_text(150) == "150 Hz");
    CHECK(band_hz_text(999) == "999 Hz");
    CHECK(band_hz_text(1000) == "1.0 kHz");
    CHECK(band_hz_text(5000) == "5.0 kHz");
    CHECK(band_hz_text(9999) == "10 kHz");
    CHECK(band_hz_text(16000) == "16 kHz");
    CHECK(band_hz_text(999.7) == "1.0 kHz");   // never "1000 Hz"
    return 0;
}

int span_text() {
    CHECK(band_span_text(20, 150) == "20-150 Hz");
    CHECK(band_span_text(150, 1000) == "150 Hz-1.0 kHz");
    CHECK(band_span_text(1000, 5000) == "1.0-5.0 kHz");
    CHECK(band_span_text(5000, 20000) == "5.0-20 kHz");
    return 0;
}

int typed() {
    double hz = 0;
    CHECK(parse_band_hz("150", hz) && std::fabs(hz - 150) < 1e-9);
    CHECK(parse_band_hz("1.2k", hz) && std::fabs(hz - 1200) < 1e-9);
    CHECK(parse_band_hz(" 1200 Hz ", hz) && std::fabs(hz - 1200) < 1e-9);
    CHECK(parse_band_hz("1,2 kHz", hz) && std::fabs(hz - 1200) < 1e-9);
    CHECK(parse_band_hz("5K", hz) && std::fabs(hz - 5000) < 1e-9);
    for (const char* bad : {"", "k", "Hz", "abc", "12 x", "-5", "0", "1e999", "nan", "1..2"}) {
        hz = -1;
        CHECK(!parse_band_hz(bad, hz));
    }
    return 0;
}

int colours() {
    // First is LOW, last is HIGH, whatever the count.
    CHECK(band_colour_slot(0, 4) == 0 && band_colour_slot(1, 4) == 1 && band_colour_slot(2, 4) == 2 &&
          band_colour_slot(3, 4) == 3);
    CHECK(band_colour_slot(0, 3) == 0 && band_colour_slot(1, 3) == 1 && band_colour_slot(2, 3) == 3);
    CHECK(band_colour_slot(0, 2) == 0 && band_colour_slot(1, 2) == 3);
    return 0;
}

int ordered() {
    // In order already: untouched, the panel's 1.26 spacing included.
    const std::vector<double> fine = {150, 150 * kBandMinRatio, 5000};
    CHECK(ordered_crossovers(fine) == fine);
    // Crossed: as the plug-in runs them, a third of an octave apart from below.
    const std::vector<double> drawn = ordered_crossovers({1000, 150, 1000});
    CHECK(drawn[0] == 1000 && std::fabs(drawn[1] - 1259.92) < 0.01 && std::fabs(drawn[2] - 1587.40) < 0.01);
    CHECK(ordered_crossovers({}).empty());
    return 0;
}

int limits() {
    const std::vector<HzRange> own = {{40, 1000}, {150, 8000}, {1000, 16000}};
    const std::vector<double> now = {150, 1000, 5000};
    // x2 dragged below x1 stops a third of an octave above it.
    CHECK(std::fabs(clamp_crossover(now, own, 1, 50) - 150 * kBandMinRatio) < 1e-9);
    // x1 dragged above x2 stops below it.
    CHECK(std::fabs(clamp_crossover(now, own, 0, 4000) - 1000 / kBandMinRatio) < 1e-9);
    // Its own range holds too.
    CHECK(clamp_crossover(now, own, 0, 5) == 40);
    CHECK(clamp_crossover(now, own, 2, 99999) == 16000);
    // Inside the limits nothing changes.
    CHECK(clamp_crossover(now, own, 1, 500) == 500);
    // Two crossovers whose ranges cannot both be honoured: nothing moves.
    const std::vector<HzRange> tight = {{100, 110}, {100, 110}};
    const std::vector<double> close = {105, 106};
    CHECK(clamp_crossover(close, tight, 1, 109) == 106);
    return 0;
}

}  // namespace

int main() {
    if (int r = hz_text()) return r;
    if (int r = span_text()) return r;
    if (int r = typed()) return r;
    if (int r = colours()) return r;
    if (int r = ordered()) return r;
    if (int r = limits()) return r;
    std::puts("band text: ok");
    return 0;
}
