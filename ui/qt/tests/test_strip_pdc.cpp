// SPDX-License-Identifier: GPL-3.0-or-later
//
// A strip's plug-in delay in frames and milliseconds beside the delay
// compensation the session aligns to (ADR-0012 section 7.3). Only what the
// state block publishes is said: no engine data reads as a dash, and a rate
// of 0 leaves the milliseconds out rather than invent them.
#include <cstdio>

#include "pdc_text.h"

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

}  // namespace

int main() {
    const StripPdc a = strip_pdc(192, 256, 48000);
    CHECK(a.text == "dly 192 \xc2\xb7 4.0 ms");
    CHECK(a.note == "Plug-in delay on this strip: 192 frames, 4.0 ms. The session aligns every path to 256 frames, 5.3 ms");
    const StripPdc none = strip_pdc(-1, 256, 48000);
    CHECK(none.text == "dly \xe2\x80\x93" && none.note.find("No engine data") == 0);
    const StripPdc zero = strip_pdc(0, 0, 44100);
    CHECK(zero.text == "dly 0 \xc2\xb7 0.0 ms");
    const StripPdc norate = strip_pdc(192, -1, 0);
    CHECK(norate.text == "dly 192" && norate.note == "Plug-in delay on this strip: 192 frames");
    if (failures == 0) std::printf("test_ui_strip_pdc: all passed\n");
    return failures == 0 ? 0 : 1;
}
