// SPDX-License-Identifier: GPL-3.0-or-later
//
// The two Finisher processors as a host drives them.
//   1. process() never allocates: operator new is counted around every
//      call, with parameter events, a profile change, a target-file load
//      from another "thread" and the telemetry publish all in play, for
//      both variants, mono and stereo;
//   2. the telemetry frame is complete and consistent: four 24-point curves,
//      eight meters, the applied curve inside the plugin's ceiling, the
//      muffled source read as muffled, the leaning one as leaning;
//   3. the ceiling holds: with the guard on no output sample passes it,
//      whatever the stages lift;
//   4. non-finite input never reaches the output;
//   5. PDC: the declared latency per variant and quality;
//   6. the generated descriptor carries the trim layout and names only ids
//      the processor has.
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <limits>
#include <memory>
#include <new>
#include <string>
#include <vector>

#include "check.h"
#include "sonora/dsp/reference_peak.h"
#include "sonora/finisher/processor.h"
#include "sonora/json/json.h"
#include "sonora/finisher/ceiling.h"
#include "sonora/native/finisher.h"
#include "sonora/native/finisher_telemetry.h"
#include "sonora/native/processor_base.h"
#include "sonora/native/state.h"
#include "sonora/plugin/telemetry.h"

using namespace sonora::native;
using namespace sonora::native::finisher_params;
namespace ui = sonora::native::finisher_ui;
namespace fin = sonora::finisher;

namespace {
std::atomic<bool> g_counting{false};
std::atomic<long> g_allocations{0};
}  // namespace

void* operator new(std::size_t n) {
    if (g_counting.load(std::memory_order_relaxed)) g_allocations.fetch_add(1, std::memory_order_relaxed);
    if (void* p = std::malloc(n == 0 ? 1 : n)) return p;
    throw std::bad_alloc();
}
void operator delete(void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }

namespace {

constexpr double kFs = 48000.0;
constexpr std::uint32_t kBlock = 128;
using Chans = std::vector<std::vector<float>>;

// A muffled, left-leaning, bursty programme: something for every stage.
Chans programme(double seconds, std::uint32_t channels) {
    const auto n = static_cast<std::size_t>(seconds * kFs);
    Chans x(channels, std::vector<float>(n));
    std::uint32_t s = 12345;
    double lp[2] = {0.0, 0.0}, lp2[2] = {0.0, 0.0};
    for (std::size_t i = 0; i < n; ++i) {
        const double burst = (i / 9600) % 4 == 0 ? 3.0 : 1.0;
        for (std::uint32_t c = 0; c < channels; ++c) {
            s = s * 1664525u + 1013904223u;
            const double w = (s >> 8) * (1.0 / 8388608.0) - 1.0;
            // Two one-poles near 390 Hz (-12 dB/octave above): duller than
            // any profile's target, so it reads as muffled.
            lp[c] += 0.05 * (w - lp[c]);
            lp2[c] += 0.05 * (lp[c] - lp2[c]);
            x[c][i] = static_cast<float>(1.0 * burst * lp2[c] * (c == 1 ? 0.6 : 1.0));
        }
    }
    return x;
}

sonora::native::Telemetry& telemetry_of(Processor& p) {
    auto* base = dynamic_cast<ProcessorBase*>(&p);
    if (base == nullptr) std::abort();
    return base->telemetry();
}

struct Driven {
    Chans y;
    long allocations = 0;
    sonora::plugin::TelemetrySnapshot snap;
    bool read = false;
};

// Blocks of kBlock; `events(block_index, out)` may add parameter events.
template <typename Events>
Driven drive(Processor& p, const Chans& x, Events&& events) {
    Driven d;
    const auto channels = static_cast<std::uint32_t>(x.size());
    d.y.assign(channels, std::vector<float>(x[0].size()));
    const Transport tr;
    std::vector<ParamEvent> ev;
    ev.reserve(8);
    g_allocations.store(0);
    std::size_t block = 0;
    for (std::size_t pos = 0; pos + kBlock <= x[0].size(); pos += kBlock, ++block) {
        const float* in[2] = {&x[0][pos], &x[channels - 1][pos]};
        float* out[2] = {&d.y[0][pos], &d.y[channels - 1][pos]};
        ev.clear();
        events(block, ev);
        // The SDK takes events sorted by offset.
        std::sort(ev.begin(), ev.end(), [](const ParamEvent& a, const ParamEvent& b) { return a.offset < b.offset; });
        const AudioBuffers io{in, out, nullptr, channels, 0, kBlock};
        g_counting.store(true);
        p.process(io, ev.data(), static_cast<std::uint32_t>(ev.size()), tr);
        g_counting.store(false);
    }
    d.allocations = g_allocations.load();
    d.read = telemetry_of(p).read(d.snap);
    return d;
}

int test_no_allocation(fin::Variant variant, std::uint32_t channels) {
    auto p = fin::make_processor(variant);
    CHECK(p->prepare(kFs, kBlock, channels));
    p->set_param(kDepth, 100.0f);
    p->set_param(kMatch, 1.0f);
    const Chans x = programme(4.0, channels);
    const std::uint32_t profiles = p->descriptor().params[kProfile].choice_count;
    const Driven d = drive(*p, x, [&](std::size_t block, std::vector<ParamEvent>& ev) {
        // Sweeps, a profile change every 100 blocks, the target switched to
        // File and back: everything a session automates.
        if (block % 7 == 0) ev.push_back({16, kRange, 0.5f + static_cast<float>(block % 50) * 0.1f});
        if (block % 11 == 0) ev.push_back({64, kOpen, static_cast<float>(block % 100)});
        if (block % 100 == 0) ev.push_back({0, kProfile, static_cast<float>((block / 100) % profiles)});
        if (block % 250 == 0) ev.push_back({32, kTarget, static_cast<float>((block / 250) % 2)});
        if (variant == fin::Variant::Master && block % 13 == 0)
            ev.push_back({100, kWidth, static_cast<float>(block % 100)});
    });
    std::printf("%s, %u ch: %ld allocations in %zu process() calls\n",
                variant == fin::Variant::Track ? "Finisher Track" : "Finisher", channels, d.allocations,
                x[0].size() / kBlock);
    CHECK(d.allocations == 0);
    CHECK(d.read);
    for (const auto& ch : d.y)
        for (float v : ch) CHECK(std::isfinite(v));
    return 0;
}

int test_telemetry() {
    auto p = make_finisher();
    CHECK(p->prepare(kFs, kBlock, 2));
    p->set_param(kDepth, 100.0f);
    p->set_param(kRange, 2.0f);
    const Chans x = programme(8.0, 2);
    const Driven d = drive(*p, x, [](std::size_t, std::vector<ParamEvent>&) {});
    CHECK(d.read && d.allocations == 0);
    const auto& s = d.snap;
    for (std::uint32_t c = 0; c < ui::kCurveCount; ++c) CHECK(s.curve_points[c] == ui::kPoints);
    // The Side curve is the Mid one plus an offset inside its ceiling; the
    // target is a bounded shape.
    for (std::uint32_t b = 0; b < ui::kPoints; ++b) {
        const float d = s.curves[ui::kCurveSide][b] - s.curves[ui::kCurveApplied][b];
        CHECK(std::isfinite(d) && std::fabs(d) <= static_cast<float>(fin::kMaxSideDb) + 0.05f);
        CHECK(std::fabs(s.curves[ui::kCurveTarget][b]) <= ui::kTargetLimitDb);
    }
    for (std::uint32_t m = 0; m < ui::kMeterCount; ++m) CHECK((s.meter_mask >> m) & 1u);
    double sum2 = 0.0, peak = 0.0;
    for (std::uint32_t b = 0; b < ui::kPoints; ++b) {
        const float g = s.curves[ui::kCurveApplied][b];
        // Range 2 dB plus the profile's air: never past the two together.
        CHECK(std::isfinite(g) && std::fabs(g) <= 2.0f + static_cast<float>(fin::kMaxAirDb) + 1e-4f);
        CHECK(std::isfinite(s.curves[ui::kCurveExcess][b]) && std::fabs(s.curves[ui::kCurveExcess][b]) <= ui::kExcessLimitDb);
        sum2 += static_cast<double>(g) * g;
        peak = std::fmax(peak, std::fabs(g));
    }
    std::printf("telemetry: openness %.1f dB, balance %.1f dB, width %.1f dB, GR comp %.2f dB, GR ceiling %.2f dB, trim RMS %.2f dB\n",
                s.meters[ui::kMeterOpen], s.meters[ui::kMeterBalance], s.meters[ui::kMeterWidth],
                s.meters[ui::kMeterGr], s.meters[ui::kMeterGrCeiling], s.meters[ui::kMeterTrimRms]);
    CHECK(peak > 1.0);                                // the muffled programme is being corrected
    CHECK(s.meters[ui::kMeterOpen] < -3.0f);          // and reads as muffled
    CHECK(std::fabs(s.meters[ui::kMeterBalance] - 4.4f) < 0.6f);  // R is 0.6 of L: 4.4 dB
    // Independent channels: as much Side as Mid, bar the 4.4 dB lean.
    CHECK(std::fabs(s.meters[ui::kMeterWidth]) < 3.0f);
    CHECK(s.meters[ui::kMeterGr] >= 0.0f && s.meters[ui::kMeterGr] <= 24.0f);
    CHECK(s.meters[ui::kMeterGrCeiling] >= 0.0f && s.meters[ui::kMeterGrCeiling] <= 12.0f);
    CHECK(std::fabs(s.meters[ui::kMeterTrimRms] - std::sqrt(sum2 / ui::kPoints)) < 1e-5);
    CHECK(s.meters[ui::kMeterIn] > -60.0f && s.meters[ui::kMeterOut] > -60.0f);
    CHECK(telemetry_of(*p).rejected() == 0);

    // Silence: finite zeros where a level has nothing to say.
    auto q = make_finisher();
    CHECK(q->prepare(kFs, kBlock, 2));
    const Chans z(2, std::vector<float>(static_cast<std::size_t>(kFs), 0.0f));
    const Driven dz = drive(*q, z, [](std::size_t, std::vector<ParamEvent>&) {});
    CHECK(dz.read);
    for (std::uint32_t b = 0; b < ui::kPoints; ++b) CHECK(dz.snap.curves[ui::kCurveApplied][b] == 0.0f);
    CHECK(dz.snap.meters[ui::kMeterGr] == 0.0f && dz.snap.meters[ui::kMeterGrCeiling] == 0.0f);
    CHECK(telemetry_of(*q).rejected() == 0);
    return 0;
}

// Loud programme, every lift engaged: the guard keeps the true-peak ceiling,
// read by the 16x reference meter (it shares no code with the detector).
int test_ceiling() {
    for (float ceiling : {-1.0f, -3.0f}) {
        auto p = make_finisher();
        CHECK(p->prepare(kFs, kBlock, 2));
        p->set_param(kDepth, 100.0f);
        p->set_param(kRange, 6.0f);
        p->set_param(kOpen, 100.0f);
        p->set_param(kCeilingDbtp, ceiling);
        Chans x = programme(6.0, 2);
        for (auto& ch : x)
            for (float& v : ch) v = std::fmax(-1.0f, std::fmin(1.0f, v * 6.0f));  // hot, clipped at full scale
        const Driven d = drive(*p, x, [](std::size_t, std::vector<ParamEvent>&) {});
        double peak = 0.0;
        for (const auto& ch : d.y)
            peak = std::fmax(peak, sonora::dsp::reference_true_peak(ch.data(), ch.size(), 0.5));
        const double limit = std::pow(10.0, (ceiling + 0.1) / 20.0);
        std::printf("ceiling %.1f dBTP: output true peak %.3f dBTP, ceiling reduction meter %.2f dB\n", ceiling,
                    20.0 * std::log10(peak), d.snap.meters[ui::kMeterGrCeiling]);
        CHECK_LE(peak, limit, "output true peak against the ceiling (+0.1 dB)");
        CHECK(peak > limit * 0.7);  // it limits, it does not just turn down
    }
    return 0;
}

// A gain that reaches (almost) 0 reads as a finite worst case on the meter,
// not as 0 dB: the take is clamped to Ceiling::kMaxReductionDb.
int test_ceiling_meter_worst_case() {
    fin::Ceiling c;
    CHECK(c.prepare(kFs, 2, 72, 0.1));
    c.set_ceiling(0.5);
    std::vector<float> l(kBlock, 0.0f), r(kBlock, 0.0f);
    l[10] = 1e12f;  // -240 dB needed
    float* io[2] = {l.data(), r.data()};
    for (int i = 0; i < 4; ++i) c.process(io, kBlock);
    const double gr = c.take_reduction_db();
    std::printf("ceiling reduction for a 1e12 sample: %.1f dB\n", gr);
    CHECK(std::isfinite(gr) && gr == fin::Ceiling::kMaxReductionDb);
    return 0;
}

// ADR-0356 decision 4: `gr` is the compressor's reduction alone and
// `gr_ceiling` the ceiling's, never summed. A signal that only the ceiling
// acts on reads 0 on the first; one that only the compressor acts on, 0 on
// the second.
struct GrPeaks {
    float comp = 0.0f, ceiling = 0.0f;
};

GrPeaks gr_peaks(Processor& p, const Chans& x) {
    GrPeaks pk;
    drive(p, x, [&](std::size_t, std::vector<ParamEvent>&) {
        sonora::plugin::TelemetrySnapshot snap;
        if (!telemetry_of(p).read(snap)) return;
        pk.comp = std::fmax(pk.comp, snap.meters[ui::kMeterGr]);
        pk.ceiling = std::fmax(pk.ceiling, snap.meters[ui::kMeterGrCeiling]);
    });
    return pk;
}

void stages_off(Processor& p) {
    for (std::uint32_t i : {kDepth, kOpen, kDynamics, kWidth, kAmbience, kBalance, kLevelMatch}) p.set_param(i, 0.0f);
}

int test_meter_split() {
    const auto n = static_cast<std::size_t>(8.0 * kFs);
    // 1 kHz at 0.9 (-0.9 dBFS) against the lowest ceiling, -3 dBTP: only the
    // ceiling acts, by about 2.1 dB.
    Chans tone(2, std::vector<float>(n));
    for (std::size_t i = 0; i < n; ++i)
        tone[0][i] = tone[1][i] = static_cast<float>(0.9 * std::sin(2.0 * 3.14159265358979 * 1000.0 * i / kFs));
    auto a = make_finisher();
    CHECK(a->prepare(kFs, kBlock, 2));
    stages_off(*a);
    a->set_param(kCeilingDbtp, -3.0f);
    const GrPeaks ceiling_only = gr_peaks(*a, tone);
    // Noise at -40 dBFS with 20 dB bursts for 10 % of the time, a ceiling
    // nothing reaches: only the compressor acts.
    Chans bursts(2, std::vector<float>(n));
    std::uint32_t s = 777;
    for (std::size_t i = 0; i < n; ++i) {
        const bool on = (i % 192000) < 19200;
        for (auto& ch : bursts) {
            s = s * 1664525u + 1013904223u;
            ch[i] = static_cast<float>(0.01 * ((s >> 8) * (1.0 / 8388608.0) - 1.0) * (on ? 10.0 : 1.0));
        }
    }
    auto b = make_finisher();
    CHECK(b->prepare(kFs, kBlock, 2));
    stages_off(*b);
    b->set_param(kDynamics, 100.0f);
    const GrPeaks comp_only = gr_peaks(*b, bursts);
    std::printf("meters: ceiling-only signal gr %.3f / gr_ceiling %.2f dB; compressor-only signal gr %.2f / gr_ceiling %.3f dB\n",
                ceiling_only.comp, ceiling_only.ceiling, comp_only.comp, comp_only.ceiling);
    CHECK(ceiling_only.comp == 0.0f && ceiling_only.ceiling > 1.5f && ceiling_only.ceiling < 3.0f);
    CHECK(comp_only.comp > 0.3f && comp_only.ceiling == 0.0f);
    return 0;
}

int test_nonfinite() {
    for (fin::Variant v : {fin::Variant::Master, fin::Variant::Track}) {
        auto p = fin::make_processor(v);
        CHECK(p->prepare(kFs, kBlock, 2));
        Chans x = programme(2.0, 2);
        for (std::size_t i = 30000; i < 30300; ++i) {
            x[0][i] = std::numeric_limits<float>::quiet_NaN();
            x[1][i] = std::numeric_limits<float>::infinity();
        }
        x[0][50000] = std::numeric_limits<float>::max();
        const Driven d = drive(*p, x, [](std::size_t, std::vector<ParamEvent>&) {});
        for (const auto& ch : d.y)
            for (float s : ch) CHECK(std::isfinite(s));
        CHECK(d.allocations == 0);
    }
    return 0;
}

// Modern with the roles' tonal stage (plan finisher.role_rack S2b): roles
// and the recording taste entries switched while playing, non-finite input
// inside a ramp. No allocation, finite output, the latency unmoved.
int test_modern_tonal_roles() {
    for (std::uint32_t ch : {2u, 1u}) {
        auto p = fin::make_processor(fin::Variant::Track);
        CHECK(p->prepare(kFs, kBlock, ch));
        const std::uint32_t latency = p->latency();
        p->set_param(kTrackEngine, 1.0f);
        Chans x = programme(3.0, ch);
        for (std::size_t i = 40000; i < 40200; ++i) x[0][i] = std::numeric_limits<float>::quiet_NaN();
        const std::uint32_t roles = p->descriptor().params[kTrackRole].choice_count;
        const Driven d = drive(*p, x, [&](std::size_t block, std::vector<ParamEvent>& ev) {
            if (block % 40 == 0) ev.push_back({0, kTrackRole, static_cast<float>((block / 40) % roles)});
            if (block % 55 == 0) ev.push_back({8, kTrackLearnTaste, static_cast<float>((block / 55) % 2)});
        });
        CHECK(d.allocations == 0);
        for (const auto& c : d.y)
            for (float s : c) CHECK(std::isfinite(s));
        CHECK(p->latency() == latency);
    }
    return 0;
}

// The Master's own stages moving (ADR-0356 sections 16, 17): Modern, role
// Dense, `tilt`, `trim` and `loud` stepped while playing, the engine flipped,
// non-finite input inside a glide. No allocation, finite, latency unmoved.
int test_master_tail_moving() {
    for (std::uint32_t ch : {2u, 1u}) {
        auto p = make_finisher();
        CHECK(p->prepare(kFs, kBlock, ch));
        const std::uint32_t latency = p->latency();
        p->set_param(kMasterEngine, 1.0f);
        p->set_param(kMasterRole, 1.0f);
        Chans x = programme(3.0, ch);
        for (std::size_t i = 50000; i < 50300; ++i) x[0][i] = std::numeric_limits<float>::quiet_NaN();
        const Driven d = drive(*p, x, [](std::size_t block, std::vector<ParamEvent>& ev) {
            if (block % 9 == 0) ev.push_back({0, kMasterTilt, static_cast<float>((block * 53) % 201) - 100.0f});
            if (block % 13 == 0) ev.push_back({17, kMasterTrim, static_cast<float>((block * 7) % 19) - 12.0f});
            if (block % 31 == 0) ev.push_back({5, kMasterLoud, static_cast<float>((block * 11) % 201)});
            if (block % 101 == 0) ev.push_back({64, kMasterEngine, static_cast<float>((block / 101) % 2 == 0)});
        });
        std::printf("Finisher, %u ch, tilt/trim/loud moving: %ld allocations\n", ch, d.allocations);
        CHECK(d.allocations == 0);
        for (const auto& c : d.y)
            for (float v : c) CHECK(std::isfinite(v));
        CHECK(p->latency() == latency);
    }
    return 0;
}

int test_latency() {
    auto live = make_finisher();
    CHECK(live->prepare(kFs, kBlock, 2));
    auto high = make_finisher();
    high->set_param(kQuality, 1.0f);
    CHECK(high->prepare(kFs, kBlock, 2));
    auto track = fin::make_processor(fin::Variant::Track);
    CHECK(track->prepare(kFs, kBlock, 2));
    std::printf("latency at 48 kHz: Finisher Live %u, High %u, Finisher Track %u samples\n", live->latency(),
                high->latency(), track->latency());
    CHECK(track->latency() == 256);                  // hop + half the 256-tap FIR
    // The Master's core: hop + half its 1024-tap FIR (config.h), then the
    // true-peak ceiling: its 1.5 ms look-ahead (72 samples) plus the 4x
    // detector's delay (Ceiling::kDetectorTaps / 2 = 24).
    CHECK(live->latency() == 640 + 72 + fin::Ceiling::kDetectorTaps / 2);
    CHECK(high->latency() - live->latency() == 1280 - 640);
    // Guard off keeps the same delay: latency never changes while playing.
    const std::uint32_t before = live->latency();
    live->set_param(kGuard, 0.0f);
    CHECK(live->latency() == before);
    return 0;
}

bool has_id(const sonora::json::Value* list, const std::string& id) {
    if (list == nullptr) return false;
    for (const auto& v : list->items()) {
        const sonora::json::Value* i = v.find("id");
        if (i != nullptr && i->text() == id) return true;
    }
    return false;
}

int test_descriptor(fin::Variant variant) {
    auto p = fin::make_processor(variant);
    const std::string text = descriptor_json(p->descriptor(), nullptr, 0, p->files(), p->ui_hints());
    sonora::json::Value d;
    sonora::json::Error err;
    CHECK(sonora::json::parse(text, d, err));
    const auto* layout = d.find("layout");
    CHECK(layout != nullptr && layout->find("kind")->text() == "trim");
    const auto* params = d.find("params");
    for (const char* k : {"depth", "range", "low", "high"}) CHECK(has_id(params, layout->find(k)->text()));
    CHECK(has_id(d.find("curves"), layout->find("applied_curve")->text()));
    CHECK(has_id(d.find("curves"), layout->find("excess_curve")->text()));
    // The share of bands at Range is derived by the host (ADR-0356): no sat meter.
    CHECK(layout->find("sat_meter") == nullptr);
    CHECK(has_id(d.find("meters"), layout->find("rms_meter")->text()));
    CHECK(has_id(d.find("files"), layout->find("target_slot")->text()));
    const auto& m = d.find("meters")->items();
    CHECK(m.size() == ui::kMeterCount);
    CHECK(m.size() <= sonora::plugin::kMaxTelemetryMeters);
    const char* ids[] = {"gr", "in", "out", "balance", "width", "open", "gr_ceiling", "trim_rms"};
    for (std::uint32_t i = 0; i < ui::kMeterCount; ++i) CHECK(m[i].find("id")->text() == ids[i]);
    const auto& curves = d.find("curves")->items();
    CHECK(curves.size() == ui::kCurveCount && curves.size() <= sonora::plugin::kMaxTelemetryCurves);
    const char* curve_ids[] = {"applied", "excess", "side", "target"};
    for (std::uint32_t i = 0; i < ui::kCurveCount; ++i) CHECK(curves[i].find("id")->text() == curve_ids[i]);
    for (std::uint32_t i = 0; i < p->ui_hints()->param_count; ++i) CHECK(has_id(params, p->ui_hints()->params[i].id));
    // Every parameter but bypass has a place in the editor, except the
    // sample-peak `ceiling`, kept only so a saved state names it (ADR-0356).
    for (std::uint32_t i = 1; i < p->descriptor().param_count; ++i) {
        if (std::string(p->descriptor().params[i].id) == "ceiling") continue;
        bool hinted = false;
        for (std::uint32_t h = 0; h < p->ui_hints()->param_count; ++h)
            hinted = hinted || std::string(p->ui_hints()->params[h].id) == p->descriptor().params[i].id;
        CHECK(hinted);
    }
    // The profile choice has one entry per profile of the data file.
    std::uint32_t count = 0;
    fin::profile_choice_ids(variant, count);
    CHECK(p->descriptor().params[kProfile].choice_count == count);
    const bool track = variant == fin::Variant::Track;
    CHECK(p->descriptor().param_count == (track ? kTrackCount : kMasterCount));
    CHECK(std::string(p->descriptor().id) == (track ? "org.sonora.finisher_track" : "org.sonora.finisher"));
    return 0;
}

// A target file loaded from a control thread is taken without a lock; a bad
// one is refused and changes nothing.
int test_target_file() {
    auto p = make_finisher();
    CHECK(p->prepare(kFs, kBlock, 2));
    FileSlots* files = p->files();
    CHECK(files != nullptr && files->slot_count() == 1 && std::string(files->slot(0).id) == "target");
    std::string error;
    CHECK(!files->load(0, "/nonexistent/finisher-target.json", error));
    CHECK(!error.empty() && files->path(0).empty());
    CHECK(!files->load(1, "", error));
    CHECK(files->load(0, "", error));  // clearing is always possible
    return 0;
}

}  // namespace

int main() {
    int r = 0;
    for (fin::Variant v : {fin::Variant::Master, fin::Variant::Track})
        for (std::uint32_t ch : {2u, 1u}) r = r != 0 ? r : test_no_allocation(v, ch);
    r = r != 0 ? r : test_telemetry();
    r = r != 0 ? r : test_ceiling();
    r = r != 0 ? r : test_ceiling_meter_worst_case();
    r = r != 0 ? r : test_meter_split();
    r = r != 0 ? r : test_nonfinite();
    r = r != 0 ? r : test_modern_tonal_roles();
    r = r != 0 ? r : test_master_tail_moving();
    r = r != 0 ? r : test_latency();
    r = r != 0 ? r : test_descriptor(fin::Variant::Master);
    r = r != 0 ? r : test_descriptor(fin::Variant::Track);
    r = r != 0 ? r : test_target_file();
    if (r == 0) std::printf("test_native_finisher_rt: pass\n");
    return r;
}
