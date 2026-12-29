// SPDX-License-Identifier: GPL-3.0-or-later
//
// ADR-0356 section 19 (plan finisher.role_rack 11h, PR B), the contract of
// the Master's Air, high cut and Notes and the Track's Width and high cut:
//   (1) ids, indices, names, units, ranges, defaults, choices, absent values
//       and not-automatable pinned; appended after `tilt` / `learn_taste`;
//       the editor hints name each one; neither variant has the other's;
//   (2) a v3 state saved before them (the *_v3_pre_air fixtures) loads every
//       new param at its default; saved and reloaded, every value round-trips;
//   (3) Classic with every new param away from neutral renders as Classic
//       without them, to the bit (Classic asks neutral; it never runs them);
//   (4) Modern with the new params at their defaults (set explicitly, and
//       after a use and back, once the 20 ms glides are over) renders as a
//       fresh Modern instance, to the bit, every role, mono and stereo;
//   (5) latency(): for every role and engine, defaults or every new param at
//       its extremes, before or after prepare(), equals a fresh instance's
//       with the same engine and role (printed). IIR only.
//   (6) the stages' neutral predicates: the default asks are neutral; any
//       non-neutral value is not.
#include <algorithm>
#include <cmath>
#include <memory>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "check.h"
#include "classic_render.h"
#include "sonora/finisher/modern/air.h"
#include "sonora/finisher/modern/band_width.h"
#include "sonora/finisher/modern/notes.h"
#include "sonora/finisher/processor.h"
#include "sonora/native/finisher.h"
#include "sonora/native/state.h"

using namespace classic_test;
using namespace sonora::native::finisher_params;
using sonora::native::ParamInfo;
using sonora::native::Processor;
using sonora::native::Taper;
using sonora::native::Unit;
namespace fin = sonora::finisher;
namespace fm = sonora::finisher::modern;

namespace {

struct Pin {
    std::uint32_t index;
    const char* id;
    const char* name;
    Unit unit;
    Taper taper;
    float min, max, def;
    // A value away from neutral, for (3), (4) and (5).
    float away;
};

const Pin kMasterPins[] = {
    {kMasterAir, "air", "Air", Unit::Decibel, Taper::Linear, -12.0f, 6.0f, 0.0f, 4.0f},
    {kMasterAirHz, "air_hz", "Air freq", Unit::Hertz, Taper::Log, 4000.0f, 16000.0f, 12000.0f, 8000.0f},
    {kMasterHicutHz, "hicut_hz", "High cut", Unit::Hertz, Taper::Log, 4000.0f, 22000.0f, 22000.0f, 9000.0f},
    {kMasterHicutSlope, "hicut_slope", "Slope", Unit::Choice, Taper::Stepped, 0.0f, 2.0f, 1.0f, 2.0f},
    {kMasterNote1Hz, "note1_hz", "Note 1", Unit::Hertz, Taper::Log, 40.0f, 16000.0f, 125.0f, 90.0f},
    {kMasterNote1Db, "note1_db", "Note 1 gain", Unit::Decibel, Taper::Linear, -12.0f, 9.0f, 0.0f, -3.0f},
    {kMasterNote1Q, "note1_q", "Note 1 Q", Unit::Q, Taper::Log, 0.5f, 12.0f, 2.0f, 6.0f},
    {kMasterNote2Hz, "note2_hz", "Note 2", Unit::Hertz, Taper::Log, 40.0f, 16000.0f, 500.0f, 700.0f},
    {kMasterNote2Db, "note2_db", "Note 2 gain", Unit::Decibel, Taper::Linear, -12.0f, 9.0f, 0.0f, 2.5f},
    {kMasterNote2Q, "note2_q", "Note 2 Q", Unit::Q, Taper::Log, 0.5f, 12.0f, 2.0f, 0.7f},
    {kMasterNote3Hz, "note3_hz", "Note 3", Unit::Hertz, Taper::Log, 40.0f, 16000.0f, 1000.0f, 2000.0f},
    {kMasterNote3Db, "note3_db", "Note 3 gain", Unit::Decibel, Taper::Linear, -12.0f, 9.0f, 0.0f, -12.0f},
    {kMasterNote3Q, "note3_q", "Note 3 Q", Unit::Q, Taper::Log, 0.5f, 12.0f, 2.0f, 12.0f},
    {kMasterNote4Hz, "note4_hz", "Note 4", Unit::Hertz, Taper::Log, 40.0f, 16000.0f, 4000.0f, 10000.0f},
    {kMasterNote4Db, "note4_db", "Note 4 gain", Unit::Decibel, Taper::Linear, -12.0f, 9.0f, 0.0f, 6.0f},
    {kMasterNote4Q, "note4_q", "Note 4 Q", Unit::Q, Taper::Log, 0.5f, 12.0f, 2.0f, 0.5f},
};

const Pin kTrackPins[] = {
    {kTrackHicutHz, "hicut_hz", "High cut", Unit::Hertz, Taper::Log, 4000.0f, 22000.0f, 22000.0f, 9000.0f},
    {kTrackHicutSlope, "hicut_slope", "Slope", Unit::Choice, Taper::Stepped, 0.0f, 2.0f, 2.0f, 0.0f},
    {kTrackMonoHz, "mono_hz", "Mono below", Unit::Hertz, Taper::Log, 20.0f, 250.0f, 20.0f, 110.0f},
    {kTrackWidthHz, "width_hz", "Width split", Unit::Hertz, Taper::Log, 100.0f, 2000.0f, 400.0f, 1000.0f},
    {kTrackWidthLow, "width_low", "Width low", Unit::Percent, Taper::Linear, 0.0f, 300.0f, 100.0f, 130.0f},
    {kTrackWidthHigh, "width_high", "Width high", Unit::Percent, Taper::Linear, 0.0f, 300.0f, 100.0f, 0.0f},
};

template <std::size_t N>
constexpr std::size_t count_of(const Pin (&)[N]) {
    return N;
}

bool is_track(fin::Variant v) { return v == fin::Variant::Track; }
const Pin* pins(fin::Variant v) { return is_track(v) ? kTrackPins : kMasterPins; }
std::size_t pin_count(fin::Variant v) { return is_track(v) ? count_of(kTrackPins) : count_of(kMasterPins); }
std::uint32_t engine_of(fin::Variant v) { return is_track(v) ? kTrackEngine : kMasterEngine; }
std::uint32_t role_of(fin::Variant v) { return is_track(v) ? kTrackRole : kMasterRole; }

bool hinted(const Processor& p, const char* id) {
    for (std::uint32_t h = 0; h < p.ui_hints()->param_count; ++h)
        if (std::string(p.ui_hints()->params[h].id) == id) return true;
    return false;
}

bool has_id(const Processor& p, const char* id) {
    for (std::uint32_t i = 0; i < p.descriptor().param_count; ++i)
        if (std::string(p.descriptor().params[i].id) == id) return true;
    return false;
}

// (1)
int test_pins(fin::Variant v) {
    CHECK(kMasterAir == kMasterTilt + 1 && kMasterNote4Q + 1 == kMasterHold && kMasterHold + 1 == kMasterCount && kMasterCount == kMasterTilt + 18);
    CHECK(kTrackHicutHz == kTrackLearnTaste + 1 && kTrackWidthHigh + 1 == kTrackHold && kTrackHold + 1 == kTrackCount &&
          kTrackCount == kTrackLearnTaste + 8);
    auto p = fin::make_processor(v);
    const auto& d = p->descriptor();
    CHECK(d.state_version == 3 && d.param_count == (is_track(v) ? kTrackCount : kMasterCount));
    for (std::size_t k = 0; k < pin_count(v); ++k) {
        const Pin& e = pins(v)[k];
        CHECK(e.index == (is_track(v) ? kTrackHicutHz : kMasterAir) + k);  // appended in this order
        const ParamInfo& info = d.params[e.index];
        CHECK(std::string(info.id) == e.id && std::string(info.name) == e.name);
        CHECK(info.unit == e.unit && info.taper == e.taper);
        CHECK(info.min == e.min && info.max == e.max && info.def == e.def && info.absent_value == e.def);
        CHECK(!info.automatable && !info.reconfigures && !info.declick && info.absent_from_id == nullptr);
        CHECK(p->param(e.index) == e.def && hinted(*p, e.id));
        if (e.unit == Unit::Choice) {
            CHECK(info.choice_count == 3 && std::string(info.choices[0]) == "12 dB/oct" &&
                  std::string(info.choices[1]) == "24 dB/oct" && std::string(info.choices[2]) == "48 dB/oct");
        }
    }
    // Neither variant carries the other's (shared: the high cut only).
    const fin::Variant ov = is_track(v) ? fin::Variant::Master : fin::Variant::Track;
    for (std::size_t k = 0; k < pin_count(ov); ++k) {
        const std::string id = pins(ov)[k].id;
        if (id != "hicut_hz" && id != "hicut_slope") CHECK(!has_id(*p, id.c_str()));
    }
    return 0;
}

std::string read_file(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    std::ostringstream o;
    o << f.rdbuf();
    return o.str();
}

// (2)
int test_state(fin::Variant v) {
    const std::string fixture = std::string(FINISHER_GOLDEN_DIR) +
                                (is_track(v) ? "/classic_state_track_v3_pre_air.json" : "/classic_state_master_v3_pre_air.json");
    const std::string old = read_file(fixture);
    CHECK(!old.empty() && old.find("\"hicut_hz\"") == std::string::npos);
    std::string err;
    auto a = fin::make_processor(v);
    for (std::size_t k = 0; k < pin_count(v); ++k) a->set_param(pins(v)[k].index, pins(v)[k].away);
    CHECK(sonora::native::load_state(*a, old, err));
    for (std::size_t k = 0; k < pin_count(v); ++k) CHECK(a->param(pins(v)[k].index) == pins(v)[k].def);
    auto b = fin::make_processor(v);
    b->set_param(engine_of(v), 1.0f);
    for (std::size_t k = 0; k < pin_count(v); ++k) b->set_param(pins(v)[k].index, pins(v)[k].away);
    const std::string saved = sonora::native::save_state(*b);
    CHECK(saved.find(is_track(v) ? "\"width_high\": 0" : "\"note4_q\": 0.5") != std::string::npos);
    auto c = fin::make_processor(v);
    CHECK(sonora::native::load_state(*c, saved, err));
    for (std::uint32_t i = 0; i < c->descriptor().param_count; ++i) CHECK(c->param(i) == b->param(i));
    return 0;
}

std::unique_ptr<Processor> make(fin::Variant v, float engine, float role, bool away) {
    auto p = fin::make_processor(v);
    p->set_param(engine_of(v), engine);
    p->set_param(role_of(v), role);
    if (!is_track(v)) p->set_param(kGuard, 0.0f);
    for (std::size_t k = 0; k < pin_count(v); ++k)
        p->set_param(pins(v)[k].index, away ? pins(v)[k].away : pins(v)[k].def);
    return p;
}

// Renders with every new param away from neutral between blocks 4 and 12,
// then back at its default.
Planar render_used(Processor& p, fin::Variant v, const Planar& x) {
    const auto channels = static_cast<std::uint32_t>(x.size());
    Planar y(channels, std::vector<float>(x[0].size()));
    if (!p.prepare(kRate, kBlock, channels)) return {};
    const sonora::native::Transport tr;
    for (std::size_t at = 0, b = 0; at < x[0].size(); at += kBlock, ++b) {
        for (std::size_t k = 0; k < pin_count(v); ++k)
            p.set_param(pins(v)[k].index, b >= 4 && b < 12 ? pins(v)[k].away : pins(v)[k].def);
        const auto n = static_cast<std::uint32_t>(std::min<std::size_t>(kBlock, x[0].size() - at));
        const float* in[2] = {x[0].data() + at, x[channels - 1].data() + at};
        float* out[2] = {y[0].data() + at, y[channels - 1].data() + at};
        p.process(sonora::native::AudioBuffers{in, out, nullptr, channels, 0, n}, nullptr, 0, tr);
    }
    return y;
}

// (3) and (4).
int test_identity(fin::Variant v) {
    const Planar x2 = make_signal(Signal::Transients, 2, static_cast<std::size_t>(0.3 * kRate));
    for (std::uint32_t ch : {1u, 2u}) {
        const Planar x(x2.begin(), x2.begin() + ch);
        auto classic = make(v, 0.0f, 0.0f, false), classic_away = make(v, 0.0f, 0.0f, true);
        const Planar ref = render(*classic, x);
        CHECK(!ref.empty() && ref == render(*classic_away, x));
        auto classic_used = make(v, 0.0f, 0.0f, false);
        CHECK(ref == render_used(*classic_used, v, x));
        const std::uint32_t roles = fin::make_processor(v)->descriptor().params[role_of(v)].choice_count;
        for (std::uint32_t role = 0; role < roles; ++role) {
            auto fresh = fin::make_processor(v);
            fresh->set_param(engine_of(v), 1.0f);
            fresh->set_param(role_of(v), static_cast<float>(role));
            if (!is_track(v)) fresh->set_param(kGuard, 0.0f);
            const Planar m = render(*fresh, x);
            auto set = make(v, 1.0f, static_cast<float>(role), false);
            CHECK(!m.empty() && m == render(*set, x));
            // Used between blocks 4 and 12, then back at the defaults: once
            // the 20 ms glides are over (block 16), the untouched output
            // again (PR C, as test_modern_tone_render).
            auto used = make(v, 1.0f, static_cast<float>(role), false);
            const Planar u = render_used(*used, v, x);
            const auto from = static_cast<long>(20 * kBlock);
            for (std::size_t c = 0; c < u.size(); ++c)
                CHECK(std::equal(u[c].begin() + from, u[c].end(), m[c].begin() + from));
        }
    }
    return 0;
}

// (5)
int test_latency(fin::Variant v) {
    const std::uint32_t roles = fin::make_processor(v)->descriptor().params[role_of(v)].choice_count;
    for (float engine : {0.0f, 1.0f})
        for (std::uint32_t role = 0; role < roles; ++role)
            for (bool away : {false, true}) {
                // The baseline: a fresh instance that never had a section 19 value set.
                auto base = fin::make_processor(v);
                base->set_param(engine_of(v), engine);
                base->set_param(role_of(v), static_cast<float>(role));
                CHECK(base->prepare(kRate, kBlock, 2));
                const std::uint32_t expected = base->latency();
                if (engine == 0.0f && role == 0 && !away)
                    std::printf("  %s Classic, no role: %u samples\n", is_track(v) ? "track" : "master", expected);
                auto p = make(v, engine, static_cast<float>(role), away);
                CHECK(p->prepare(kRate, kBlock, 2) && p->latency() == expected);
                for (std::size_t k = 0; k < pin_count(v); ++k) {
                    const Pin& e = pins(v)[k];
                    for (float val : {e.min, e.max, e.def}) {
                        p->set_param(e.index, val);
                        CHECK(p->latency() == expected);
                    }
                }
                CHECK(p->prepare(kRate, kBlock, 2) && p->latency() == expected);
            }
    std::printf("  %s: latency at 48 kHz unchanged by every section 19 value, %u roles x 2 engines\n",
                is_track(v) ? "track" : "master", roles);
    return 0;
}

// (6)
int test_neutral() {
    CHECK(fm::air_neutral(fm::AirAsk{}) && fm::high_cut_neutral(fm::HighCutAsk{}));
    CHECK(fm::notes_neutral(fm::NotesAsk{}) && fm::width_neutral(fm::WidthAsk{}));
    fm::AirAsk air;
    air.hz = 5000.0f;
    CHECK(fm::air_neutral(air));
    air.db = 0.1f;
    CHECK(!fm::air_neutral(air));
    fm::HighCutAsk cut;
    cut.slope = fm::HighCutSlope::Db12;
    CHECK(fm::high_cut_neutral(cut));
    cut.hz = 21999.0f;
    CHECK(!fm::high_cut_neutral(cut));
    fm::NotesAsk notes;
    notes.notes[3].q = 9.0f;
    CHECK(fm::notes_neutral(notes));
    notes.notes[3].db = -0.1f;
    CHECK(!fm::notes_neutral(notes));
    for (int k = 0; k < 3; ++k) {
        fm::WidthAsk w;
        w.split_hz = 1500.0f;
        CHECK(fm::width_neutral(w));
        (k == 0 ? w.mono_hz : k == 1 ? w.low_percent : w.high_percent) = 101.0f;
        CHECK(!fm::width_neutral(w));
    }
    CHECK(fm::kNoteDefaultHz[0] == 125.0f && fm::kNoteDefaultHz[1] == 500.0f && fm::kNoteDefaultHz[2] == 1000.0f &&
          fm::kNoteDefaultHz[3] == 4000.0f);
    return 0;
}

}  // namespace

int main() {
    int failed = test_neutral();
    for (fin::Variant v : {fin::Variant::Master, fin::Variant::Track})
        failed += test_pins(v) + test_state(v) + test_identity(v) + test_latency(v);
    if (failed == 0) std::printf("test_native_finisher_air_width_contract: pass\n");
    return failed == 0 ? 0 : 1;
}
