// SPDX-License-Identifier: GPL-3.0-or-later
// The tune verb's note list (ADR-0360 section 5): round trip, the largest
// list, and every refusal naming its reason.
#include <cstdio>
#include <string>

#include "sonora/api/pitch_tune.h"

using namespace sonora::api;

static int failures = 0;
#define CHECK(c)                                                         \
    do {                                                                 \
        if (!(c)) {                                                      \
            std::fprintf(stderr, "%s:%d: CHECK(%s)\n", __FILE__, __LINE__, #c); \
            ++failures;                                                  \
        }                                                                \
    } while (0)

static bool refuses(const std::string& text, const std::string& fragment) {
    TuneSpec spec;
    std::string why;
    if (parse_tune_param(text, spec, why)) return false;
    if (why.find(fragment) == std::string::npos) {
        std::fprintf(stderr, "refusal '%s' lacks '%s'\n", why.c_str(), fragment.c_str());
        return false;
    }
    return why.compare(0, 6, "tune: ") == 0;
}

static TuneNote widest(uint64_t start) {
    TuneNote n;
    n.start = start;
    n.end = start + 1;
    n.target_cents = -4800;
    n.correction_pct = 100;
    n.drift_pct = 100;
    n.vibrato_pct = 200;
    n.transition_ms = 1000;
    n.formant_cents = -700;
    n.gain_db = -47.99;
    n.vibrato_rate_hz = 11.99;
    n.vibrato_depth_cents = 200;
    n.vibrato_delay_ms = 5000;
    n.vibrato_attack_ms = 5000;
    return n;
}

static void test_round_trip_short_and_full() {
    TuneSpec spec;
    TuneNote a;
    a.start = 0;
    a.end = 4800;
    a.target_cents = -900;
    spec.notes.push_back(a);
    TuneNote b = a;
    b.start = 4800;
    b.end = 9600;
    b.gain_db = -6.0;
    b.vibrato_rate_hz = 5.5;
    b.vibrato_depth_cents = 30;
    b.vibrato_delay_ms = 150;
    b.vibrato_attack_ms = 300;
    spec.notes.push_back(b);
    const std::string text = format_tune_param(spec);
    CHECK(text == "n=0:4800:-900:100:50:100:0;n=4800:9600:-900:100:50:100:0:0:-6:5.5:30:150:300");
    TuneSpec back;
    std::string why;
    CHECK(parse_tune_param(text, back, why));
    CHECK(back.notes.size() == 2);
    CHECK(format_tune_param(back) == text);
    CHECK(back.notes[1].vibrato_rate_hz == 5.5);
    CHECK(back.notes[1].gain_db == -6.0);
}

// A whole vocal corrected at once: as many plain corrections as the limit
// allows five minutes at 48 kHz to hold.
static void test_a_whole_vocal_round_trips() {
    TuneSpec spec;
    for (std::size_t i = 0; i < 1200; ++i) {
        TuneNote n;
        n.start = 12000 * i;
        n.end = n.start + 9600;
        n.target_cents = -1200;
        spec.notes.push_back(n);
    }
    std::string why;
    CHECK(validate_tune_spec(spec, why));
    const std::string text = format_tune_param(spec);
    CHECK(text.size() <= kMaxTuneParamChars);
    TuneSpec back;
    CHECK(parse_tune_param(text, back, why));
    CHECK(back.notes.size() == spec.notes.size());
    CHECK(format_tune_param(back) == text);
}

static void test_too_long_a_list_is_refused() {
    TuneSpec spec;
    const uint64_t big = uint64_t{1} << 47;
    for (std::size_t i = 0; i < kMaxTuneNotes; ++i) spec.notes.push_back(widest(big + i));
    std::string why;
    CHECK(validate_tune_spec(spec, why));
    TuneSpec untouched;
    // Every field at its widest: the characters run out before the notes.
    CHECK(!parse_tune_param(format_tune_param(spec), untouched, why));
    CHECK(why.find("split the region and tune each part") != std::string::npos);
    spec.notes.push_back(widest(big + kMaxTuneNotes));
    CHECK(!validate_tune_spec(spec, why));
    CHECK(why.find("split the region and tune each part") != std::string::npos);
    CHECK(untouched.notes.empty());
}

// ADR-0398: a note heard elsewhere than it was sung.
static void test_moved_notes() {
    const std::string text =
        "n=1000:2000:0:0:100:100:0;"
        "n=3000:4000:0:0:100:100:0:0:0:0:0:0:0:-200:100;"
        "n=4000:5000:0:0:100:100:0:0:0:0:0:0:0:100:0";
    TuneSpec spec;
    std::string why;
    CHECK(parse_tune_param(text, spec, why));
    CHECK(spec.notes.size() == 3 && !tune_moved(spec.notes[0]));
    CHECK(tune_heard_start(spec.notes[1]) == 2800 && tune_heard_end(spec.notes[1]) == 4100);
    CHECK(format_tune_param(spec) == text);
    CHECK(tune_notes_fit(spec, 5000, why));

    const std::string head = "n=1000:2000:0:0:100:100:0;";
    const std::string plain = ":0:0:100:100:0:0:0:0:0:0:0:";
    CHECK(refuses(head + "n=2500:3500" + plain + "-500:-500", "onto the note before"));
    CHECK(refuses(head + "n=2000:3500" + plain + "100:0", "away from the note it touches"));
    CHECK(refuses("n=100:200" + plain + "-101:0", "before the region"));
    CHECK(refuses("n=100:200" + plain + "0:301", "stretched past"));
    CHECK(refuses("n=100:200" + plain + "76:0", "squeezed"));
    CHECK(refuses("n=100:200" + plain + "0", "needs START"));
    CHECK(refuses("n=100:200" + plain + "1.5:0", "frame counts"));
    CHECK(refuses("n=100:200" + plain + "1920001:1920001", "too far"));

    // The region's edges have no audio behind them.
    TuneSpec edge;
    CHECK(parse_tune_param("n=0:1000" + plain + "10:0", edge, why));
    CHECK(!tune_notes_fit(edge, 5000, why) && why.find("edge") != std::string::npos);
    CHECK(parse_tune_param("n=100:1000" + plain + "0:50", edge, why));
    CHECK(tune_notes_fit(edge, 1050, why) && !tune_notes_fit(edge, 1049, why));
    CHECK(!tune_notes_fit(edge, 1000, why));
}

static void test_refusals() {
    CHECK(refuses("", "no notes"));
    CHECK(refuses("n=10:5:0:100:50:100:0", "empty"));
    CHECK(refuses("n=0:10:0:100:50:100:0;n=5:20:0:100:50:100:0", "overlaps"));
    CHECK(refuses("n=10:20:0:100:50:100:0;n=0:5:0:100:50:100:0", "does not start after"));
    CHECK(refuses("n=0:10:4801:100:50:100:0", "target"));
    CHECK(refuses("n=0:10:0:101:50:100:0", "correction"));
    CHECK(refuses("n=0:10:0:100:-1:100:0", "drift"));
    CHECK(refuses("n=0:10:0:100:50:201:0", "vibrato"));
    CHECK(refuses("n=0:10:0:100:50:100:1001", "transition"));
    CHECK(refuses("n=0:10:0:100:50:100:0:701", "formant"));
    CHECK(refuses("n=0:10:0:100:50:100:0:0:13", "gain"));
    CHECK(refuses("n=0:10:0:100:50:100:0:0:0:12.5:10:0:0", "rate"));
    CHECK(refuses("n=0:10:0:100:50:100:0:0:0:0:10:0:0", "no rate"));
    CHECK(refuses("n=0:10:0:100:50:100:0:0:0:5:10:5001:0", "delay or attack"));
    CHECK(refuses("n=0:10:0:100:50:100:0:0:0:5:10", "needs START"));
    CHECK(refuses("n=0:10:0:100:50:100", "needs START"));
    CHECK(refuses("x=0:10:0:100:50:100:0", "n="));
    CHECK(refuses("n=0:1,5:0:100:50:100:0", "frame number"));
    CHECK(refuses("n=0:10:0:100:50:100:0:0:1,5", "dB"));
    CHECK(refuses(std::string(kMaxTuneParamChars + 1, 'n'), "split the region"));
}

static void test_notes_fit() {
    TuneSpec spec;
    TuneNote n;
    n.start = 0;
    n.end = 100;
    spec.notes.push_back(n);
    std::string why;
    CHECK(tune_notes_fit(spec, 100, why));
    CHECK(!tune_notes_fit(spec, 99, why));
    CHECK(why.find("past the region") != std::string::npos);
}

int main() {
    test_round_trip_short_and_full();
    test_a_whole_vocal_round_trips();
    test_too_long_a_list_is_refused();
    test_moved_notes();
    test_refusals();
    test_notes_fit();
    if (failures != 0) {
        std::fprintf(stderr, "%d failure(s)\n", failures);
        return 1;
    }
    std::puts("api_pitch_tune: ok");
    return 0;
}
