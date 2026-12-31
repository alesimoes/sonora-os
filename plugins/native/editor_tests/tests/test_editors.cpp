// SPDX-License-Identifier: GPL-3.0-or-later
//
// native.editors, processor side (ADR-0057): for the compressor, the FET, the
// opto, the limiter and the EQ,
//   - the UiHints each declares agree with its parameter table (a hint for a
//     parameter that is not there, a switch on a continuous parameter, a
//     curve_source naming no curve would mislead the editor built from it);
//   - process() publishes the meters it declares: input and output level,
//     and the gain reduction, which is zero on silence and not on a signal
//     over the threshold;
//   - the EQ's response and the compressor's transfer curve are the curves
//     the settings make, written by the host through the model and never by
//     process() (one writer per curve, ADR-0272);
//   - the EQs feed the spectrum rings only while an editor asks;
//   - none of that allocates once the processor is prepared.
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <new>
#include <set>
#include <string>
#include <vector>

#include "sonora/native/clip.h"
#include "sonora/native/compressor.h"
#include "sonora/native/deesser.h"
#include "sonora/native/dehum.h"
#include "sonora/native/gate.h"
#include "sonora/native/sub.h"
#include "sonora/native/eq.h"
#include "sonora/native/fet.h"
#include "sonora/native/limiter.h"
#include "sonora/native/mixbus.h"
#include "sonora/native/opto.h"
#include "sonora/native/passiveeq.h"
#include "sonora/native/processor_base.h"
#include "sonora/native/response_curves.h"
#include "sonora/native/varimu.h"

namespace {
int failures = 0;
std::atomic<long> g_allocations{0};
}  // namespace

#define CHECK(c)                                                              \
    do {                                                                      \
        if (!(c)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); \
            ++failures;                                                       \
        }                                                                     \
    } while (0)

void* operator new(std::size_t size) {
    g_allocations.fetch_add(1, std::memory_order_relaxed);
    if (void* p = std::malloc(size > 0 ? size : 1)) return p;
    throw std::bad_alloc();
}
void operator delete(void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }

using namespace sonora;
using namespace sonora::native;

namespace {

constexpr std::uint32_t kBlock = 256;
constexpr double kRate = 48000.0;

struct Rig {
    std::unique_ptr<Processor> p;
    ProcessorBase* base = nullptr;
    double phase = 0.0;

    explicit Rig(std::unique_ptr<Processor> processor) : p(std::move(processor)) {
        base = dynamic_cast<ProcessorBase*>(p.get());
        CHECK(base != nullptr);
        CHECK(p->prepare(kRate, kBlock, 2));
    }

    // `blocks` of a 1 kHz sine at `db` dBFS on both channels (silence below -150).
    void run(int blocks, double db) {
        float l[kBlock], r[kBlock], ol[kBlock], orr[kBlock];   // on the stack: no_allocation() counts
        const float* in[2] = {l, r};
        float* out[2] = {ol, orr};
        const double amp = db < -150.0 ? 0.0 : std::pow(10.0, db / 20.0);
        for (int b = 0; b < blocks; ++b) {
            for (std::uint32_t i = 0; i < kBlock; ++i) {
                l[i] = r[i] = static_cast<float>(amp * std::sin(phase));
                phase += 2.0 * 3.14159265358979323846 * 1000.0 / kRate;
            }
            AudioBuffers io{in, out, nullptr, 2, 0, kBlock};
            p->process(io, nullptr, 0, Transport{});
        }
    }

    bool read(plugin::TelemetrySnapshot& s) const { return base->telemetry().read(s); }
    void set(std::uint32_t index, float v) { CHECK(p->set_param(index, v)); }
};

bool has_unit(const ParamInfo& p, Unit u) { return p.unit == u; }

// The hints agree with the table.
void hints_are_coherent(Processor& proc, const char* who) {
    const UiHints* ui = proc.ui_hints();
    if (ui == nullptr) {
        std::fprintf(stderr, "%s: no ui_hints\n", who);
        ++failures;
        return;
    }
    const Descriptor& d = proc.descriptor();
    std::set<std::string> seen, curves, meters;
    CHECK(ui->meter_count <= plugin::kMaxTelemetryMeters && ui->curve_count <= plugin::kMaxTelemetryCurves);
    for (std::uint32_t i = 0; i < ui->curve_count; ++i) {
        const CurveDecl& c = ui->curves[i];
        CHECK(curves.insert(c.id).second);
        CHECK(c.points >= 2 && c.points <= plugin::kMaxCurvePoints);
        CHECK(c.x_min < c.x_max && c.y_min < c.y_max);
        CHECK(!c.x_log || c.x_min > 0.0f);
    }
    for (std::uint32_t i = 0; i < ui->meter_count; ++i) {
        CHECK(meters.insert(ui->meters[i].id).second);
        CHECK(ui->meters[i].min < ui->meters[i].max);
    }
    for (std::uint32_t k = 0; k < ui->param_count; ++k) {
        const ParamHint& h = ui->params[k];
        CHECK(seen.insert(h.id).second);
        const ParamInfo* info = nullptr;
        for (std::uint32_t i = 0; i < d.param_count; ++i)
            if (std::strcmp(d.params[i].id, h.id) == 0) info = &d.params[i];
        if (info == nullptr) {
            std::fprintf(stderr, "%s: hint for unknown parameter %s\n", who, h.id);
            ++failures;
            continue;
        }
        CHECK(h.section == nullptr || std::strlen(h.section) <= 64);
        if (h.widget == Widget::Switch) CHECK(has_unit(*info, Unit::Toggle) || info->choice_count == 2);
        if (h.widget == Widget::Choice) CHECK(info->choice_count >= 2);
        if (h.curve_source != nullptr) CHECK(curves.count(h.curve_source) == 1);
    }
}

// Silence reads as no reduction and a floor level; a loud signal moves the
// input meter to where it is and the reduction off zero.
void publishes_meters(Rig& rig, const char* who, std::uint32_t gr, std::uint32_t in, std::uint32_t out,
                      double loud_db) {
    plugin::TelemetrySnapshot s;
    rig.run(8, -200.0);
    CHECK(rig.read(s));
    CHECK(s.sequence > 0);
    CHECK((s.meter_mask & ((1u << gr) | (1u << in) | (1u << out))) == ((1u << gr) | (1u << in) | (1u << out)));
    CHECK(s.meters[in] <= -100.0f);
    CHECK(s.meters[gr] < 0.5f);
    rig.run(200, loud_db);
    CHECK(rig.read(s));
    if (std::fabs(s.meters[in] - loud_db) > 1.0f || !(s.meters[gr] > 0.5f) || !std::isfinite(s.meters[out])) {
        std::fprintf(stderr, "%s: in %.2f (want %.1f) gr %.2f out %.2f\n", who, double(s.meters[in]), loud_db,
                     double(s.meters[gr]), double(s.meters[out]));
        ++failures;
    }
}

// What the host's control thread does: copy the parameter values and
// publish the model's curves through the one writer (ADR-0272 §2).
bool host_curves(Processor& p, int band, plugin::TelemetrySnapshot& s) {
    const Descriptor& d = p.descriptor();
    std::vector<float> values(d.param_count);
    for (std::uint32_t i = 0; i < d.param_count; ++i) values[i] = p.param(i);
    Telemetry t{Telemetry::Deferred{}};
    t.begin();
    t.meter(0, 0.0f);  // a frame: the snapshot needs one meter write to read
    t.end();
    CHECK(p.response() != nullptr);
    if (p.response() == nullptr) return false;
    if (!publish_response(*p.response(), ParamSnapshot{values.data(), d.param_count}, kRate, band, t)) return false;
    return t.read(s);
}

void dynamics() {
    {
        Rig r(make_compressor());
        hints_are_coherent(*r.p, "compressor");
        r.set(compressor::kThreshold, -30.0f);
        r.set(compressor::kRatio, 8.0f);
        publishes_meters(r, "compressor", 0, 1, 2, -6.0);
        // The transfer curve is the gain computer at these settings, and
        // process() did not write it.
        plugin::TelemetrySnapshot s;
        CHECK(host_curves(*r.p, -1, s) && s.curve_points[0] == plugin::kMaxCurvePoints);
        CHECK(std::fabs(s.curves[0][0] - (-60.0f)) < 0.01f);            // below the knee: unity
        CHECK(std::fabs(s.curves[0][127] - (-30.0f + 30.0f / 8.0f)) < 0.2f);  // 0 dB in
        r.set(compressor::kRatio, 2.0f);
        CHECK(host_curves(*r.p, -1, s) && std::fabs(s.curves[0][127] - (-30.0f + 30.0f / 2.0f)) < 0.2f);
        CHECK(s.curve_points[1] == 0);
        CHECK(r.base->telemetry().curve_violations() == 0);
    }
    {
        Rig r(make_fet());
        hints_are_coherent(*r.p, "fet");
        r.set(fet::kInput, 12.0f);
        publishes_meters(r, "fet", 0, 1, 2, -6.0);
    }
    {
        Rig r(make_opto());
        hints_are_coherent(*r.p, "opto");
        r.set(opto::kPeakReduction, 100.0f);
        publishes_meters(r, "opto", 0, 1, 2, -6.0);
    }
    {
        Rig r(make_limiter());
        hints_are_coherent(*r.p, "limiter");
        r.set(limiter::kInput, 12.0f);
        publishes_meters(r, "limiter", 0, 1, 2, -6.0);
    }
}

// The dynamics that gained meters in ADR-0272: slot 1 and 2 are the levels
// and slot 0 is a finite gain reduction.
void levels_and_gain_reduction(std::unique_ptr<Processor> proc, const char* who) {
    Rig r(std::move(proc));
    hints_are_coherent(*r.p, who);
    plugin::TelemetrySnapshot s;
    r.run(200, -6.0);
    CHECK(r.read(s));
    CHECK((s.meter_mask & 7u) == 7u);
    if (std::fabs(s.meters[1] - (-6.0f)) > 1.0f || !std::isfinite(s.meters[0]) || s.meters[0] < 0.0f) {
        std::fprintf(stderr, "%s: in %.2f gr %.2f\n", who, double(s.meters[1]), double(s.meters[0]));
        ++failures;
    }
    CHECK(r.base->telemetry().curve_violations() == 0);
    CHECK(host_curves(*r.p, -1, s) && s.curve_points[0] == plugin::kMaxCurvePoints);
}

void more_dynamics() {
    levels_and_gain_reduction(make_gate(), "gate");
    levels_and_gain_reduction(make_deesser(), "deesser");
    levels_and_gain_reduction(make_mixbus(), "mixbus");
    levels_and_gain_reduction(make_varimu(), "varimu");
    // A gate shut by a threshold at 0 dB reports the reduction it applies.
    Rig r(make_gate());
    r.set(gate::kThreshold, 0.0f);
    r.set(gate::kRange, -30.0f);
    r.run(400, -6.0);
    plugin::TelemetrySnapshot s;
    CHECK(r.read(s) && s.meters[0] > 20.0f);
}

void eq_curve() {
    Rig r(make_eq());
    hints_are_coherent(*r.p, "eq");
    plugin::TelemetrySnapshot s;
    r.run(4, -20.0);
    CHECK(r.read(s));
    CHECK((s.meter_mask & 3u) == 3u);                       // in and out
    CHECK(host_curves(*r.p, -1, s) && s.curve_points[0] == plugin::kMaxCurvePoints);
    // Defaults: every band at 0 dB, the filters off: a flat response.
    for (std::uint32_t i = 0; i < plugin::kMaxCurvePoints; ++i) CHECK(std::fabs(s.curves[0][i]) < 0.1f);
    // A +12 dB bell at 1 kHz: the curve peaks there and is flat far away.
    r.set(eq::bell(1, 2), 12.0f);
    CHECK(host_curves(*r.p, -1, s));
    std::uint32_t peak = 0;
    for (std::uint32_t i = 0; i < plugin::kMaxCurvePoints; ++i)
        if (s.curves[0][i] > s.curves[0][peak]) peak = i;
    const double want = 127.0 * std::log(1000.0 / 20.0) / std::log(1000.0);  // index of 1 kHz
    CHECK(std::fabs(double(peak) - want) <= 2.0);
    CHECK(std::fabs(s.curves[0][peak] - 12.0f) < 0.5f);
    CHECK(std::fabs(s.curves[0][0]) < 0.5f);
    // The selected band alone: bell 2 is band 5, and the sum is not its curve
    // while another band moves.
    CHECK(host_curves(*r.p, 5, s) && s.curve_points[1] == plugin::kMaxCurvePoints);
    CHECK(std::fabs(s.curves[1][peak] - 12.0f) < 0.5f);
    // A high-pass at 200 Hz takes the bottom of the range off.
    r.set(eq::kHpfOn, 1.0f);
    r.set(eq::kHpfFreq, 200.0f);
    CHECK(host_curves(*r.p, -1, s));
    CHECK(s.curves[0][0] < -15.0f);
    // The output gain moves the whole curve.
    r.set(eq::kHpfOn, 0.0f);
    r.set(eq::bell(1, 2), 0.0f);
    r.set(eq::kOutput, -6.0f);
    CHECK(host_curves(*r.p, -1, s));
    CHECK(std::fabs(s.curves[0][64] - (-6.0f)) < 0.1f);
    CHECK(r.base->telemetry().curve_violations() == 0);
    // The drag handles name real parameters.
    GraphNode nodes[16];
    const std::uint32_t n = r.p->response()->nodes(ParamSnapshot{nullptr, 0}, nodes, 16);
    CHECK(n == 8);
    for (std::uint32_t i = 0; i < n; ++i) {
        CHECK(nodes[i].x_param >= 0 && static_cast<std::uint32_t>(nodes[i].x_param) < eq::kParamCount);
        CHECK(std::isfinite(nodes[i].x) && std::isfinite(nodes[i].y));
    }
}

// A dynamic band publishes how far it has moved from its set gain; a band that
// never was dynamic declares nothing to a reader.
void eq_dynamic_meter() {
    Rig r(make_eq());
    r.set(eq::band_ext(3, eq::kBandRange), -9.0f);  // bell 2, at 1 kHz
    plugin::TelemetrySnapshot s;
    r.run(400, -6.0);
    CHECK(r.read(s));
    CHECK((s.meter_mask & 0xFCu) == (1u << 5));  // slot 2 + gain band 3
    CHECK(std::fabs(s.meters[5] + 9.0f) < 0.2f);
    r.set(eq::band_ext(3, eq::kBandRange), 0.0f);
    r.run(4, -6.0);
    CHECK(r.read(s) && s.meters[5] == 0.0f);
}

// The level a band's threshold is compared with: a known sine reads as itself,
// and the gain starts to move where that level comes within the 6 dB knee.
void eq_level_meter() {
    constexpr std::uint32_t kLevel = 8 + 3, kMoved = 2 + 3;  // bell 2, at 1 kHz
    plugin::TelemetrySnapshot s;
    Rig r(make_eq());
    r.run(4, -24.0);
    CHECK(r.read(s) && (s.meter_mask >> 8) == 0);  // nobody looks and no band is dynamic
    // An editor is open: every band's level, with no range set.
    r.base->telemetry().set_spectrum_wanted(true);
    r.run(200, -24.0);
    CHECK(r.read(s) && (s.meter_mask >> 8) == 0x3Fu && (s.meter_mask & 0xFCu) == 0);
    CHECK(std::fabs(s.meters[kLevel] + 24.0f) < 0.1f);
    CHECK(s.meters[8] < -40.0f);  // the low shelf at 100 Hz hears little of it
    // A hit the editor did not read in time is still there, then falls.
    r.run(1, -200.0);
    CHECK(r.read(s) && s.meters[kLevel] > -24.7f);
    r.run(200, -200.0);
    CHECK(r.read(s) && s.meters[kLevel] < -80.0f);

    // Closed again: a dynamic band says its level all the same.
    r.base->telemetry().set_spectrum_wanted(false);
    constexpr float kThreshold = -30.0f, kRange = -9.0f;
    r.set(eq::band_ext(3, eq::kBandThreshold), kThreshold);
    r.set(eq::band_ext(3, eq::kBandRange), kRange);
    for (const double db : {-40.0, -33.5, -31.0, -30.0, -28.0, -25.0, -10.0}) {
        r.run(600, db);
        CHECK(r.read(s));
        CHECK(std::fabs(s.meters[kLevel] - float(db)) < 0.1f);
        const double over = db - kThreshold;
        const double by = over <= -3.0 ? 0.0 : over < 3.0 ? (over + 3.0) * (over + 3.0) / 12.0 : over;
        const double want = -std::fmin(by, 9.0);
        if (std::fabs(s.meters[kMoved] - want) > 0.1) {
            std::fprintf(stderr, "eq level %.1f: moved %.2f, want %.2f\n", db, double(s.meters[kMoved]), want);
            ++failures;
        }
        if (over < -3.0) CHECK(s.meters[kMoved] == 0.0f);
    }
}

// An open editor is not heard: the same samples with the levels metered or
// not, a band turned dynamic on the way.
void eq_level_meter_is_silent() {
    Rig a(make_eq()), b(make_eq());
    b.base->telemetry().set_spectrum_wanted(true);
    float in[2][kBlock], oa[2][kBlock], ob[2][kBlock];
    const float* ins[2] = {in[0], in[1]};
    float* outa[2] = {oa[0], oa[1]};
    float* outb[2] = {ob[0], ob[1]};
    double phase = 0.0, worst = 0.0;
    for (int n = 0; n < 120; ++n) {
        if (n == 40) {
            a.set(eq::band_ext(3, eq::kBandRange), -12.0f);
            b.set(eq::band_ext(3, eq::kBandRange), -12.0f);
        }
        for (std::uint32_t i = 0; i < kBlock; ++i) {
            in[0][i] = in[1][i] = static_cast<float>(0.4 * std::sin(phase));
            phase += 2.0 * 3.14159265358979323846 * 900.0 / kRate;
        }
        AudioBuffers ia{ins, outa, nullptr, 2, 0, kBlock}, ib{ins, outb, nullptr, 2, 0, kBlock};
        a.p->process(ia, nullptr, 0, Transport{});
        b.p->process(ib, nullptr, 0, Transport{});
        for (int c = 0; c < 2; ++c)
            for (std::uint32_t i = 0; i < kBlock; ++i) worst = std::fmax(worst, std::fabs(double(oa[c][i]) - ob[c][i]));
    }
    CHECK(worst == 0.0);
}

// The EQs feed the spectrum rings only while an editor asks, and a ring
// holds what went in and what came out.
void spectrum_tap(std::unique_ptr<Processor> proc, const char* who) {
    Rig r(std::move(proc));
    CHECK(r.p->response() != nullptr && r.p->response()->spectrum());
    Telemetry& t = r.base->telemetry();
    r.run(8, -6.0);
    CHECK(t.block().spectrum_pre.written.load() == 0);   // nobody asked: nothing copied
    t.set_spectrum_wanted(true);
    r.run(8, -6.0);
    const std::uint32_t pre = t.block().spectrum_pre.written.load();
    const std::uint32_t post = t.block().spectrum_post.written.load();
    if (pre != 8 * kBlock || post != 8 * kBlock) {
        std::fprintf(stderr, "%s: spectrum pre %u post %u, want %u\n", who, pre, post, 8 * kBlock);
        ++failures;
    }
    float tmp[kBlock];
    std::uint32_t cursor = 0, lost = 0;
    const std::uint32_t got = t.block().spectrum_pre.read(cursor, tmp, kBlock, lost);
    CHECK(got > 0);
    float top = 0.0f;
    for (std::uint32_t i = 0; i < got; ++i) top = std::fmax(top, std::fabs(tmp[i]));
    CHECK(top > 0.4f && top < 2.1f);  // the mono sum (or mean) of two -6 dB channels
}

// A processor with a model that still writes a curve from process() is
// caught: the write is dropped and counted.
void single_writer() {
    Rig r(make_eq());
    r.base->telemetry().curve(0, nullptr, 0);
    CHECK(r.base->telemetry().curve_violations() == 1);
}

// The publish path allocates nothing once prepared, with the spectrum
// tap on.
void no_allocation() {
    Rig comp(make_compressor());
    Rig eq(make_eq());
    eq.base->telemetry().set_spectrum_wanted(true);
    comp.run(2, -20.0);
    eq.run(2, -20.0);
    const long before = g_allocations.load();
    for (int i = 0; i < 50; ++i) {
        comp.run(1, -10.0);
        eq.run(1, -10.0);
        eq.set(eq::bell(1, 2), static_cast<float>(i % 12));
    }
    CHECK(g_allocations.load() == before);
    // And evaluating a model touches the heap not at all.
    const Descriptor& d = eq.p->descriptor();
    std::vector<float> values(d.param_count);
    for (std::uint32_t i = 0; i < d.param_count; ++i) values[i] = eq.p->param(i);
    Telemetry t{Telemetry::Deferred{}};
    const long mid = g_allocations.load();
    for (int i = 0; i < 20; ++i) publish_response(*eq.p->response(), ParamSnapshot{values.data(), d.param_count}, kRate, 5, t);
    publish_response(*comp.p->response(), ParamSnapshot{nullptr, 0}, kRate, -1, t);
    CHECK(g_allocations.load() == mid);
}

}  // namespace

// AS De-Hum: the lamp, the readout and the comb window read these (ADR-0370):
// the f0, harmonics and status meters and the 128-point "removed" curve, from
// process(); and a 60 Hz hum with all its harmonics gets locked.
void dehum_editor() {
    Rig r(make_dehum());
    hints_are_coherent(*r.p, "dehum");
    r.set(dehum::kMains, 2.0f);
    plugin::TelemetrySnapshot s;
    // Ten seconds of a 60 Hz sine and its first harmonics.
    float l[kBlock], o[kBlock];
    const float* in[2] = {l, l};
    float* out[2] = {o, o};
    double ph = 0.0;
    for (int b = 0; b < 3750; ++b) {
        for (std::uint32_t i = 0; i < kBlock; ++i) {
            double v = 0.0;
            for (int n = 1; n <= 40; ++n) v += 0.01 / n * std::sin(n * ph);
            l[i] = static_cast<float>(v);
            ph += 2.0 * 3.14159265358979323846 * 60.0 / kRate;
        }
        AudioBuffers io{in, out, nullptr, 2, 0, kBlock};
        r.p->process(io, nullptr, 0, Transport{});
    }
    CHECK(r.read(s));
    const std::uint32_t mask = (1u << dehum::kMeterF0) | (1u << dehum::kMeterHarmonics) | (1u << dehum::kMeterStatus);
    CHECK((s.meter_mask & mask) == mask);
    CHECK(std::fabs(s.meters[dehum::kMeterF0] - 60.0f) < 0.05f);
    CHECK(s.meters[dehum::kMeterStatus] > 1.5f);
    CHECK(s.curve_points[dehum::kCurveRemoved] == dehum::kCombPoints);
    float peak = -200.0f;
    for (std::uint32_t i = 0; i < dehum::kCombPoints; ++i) peak = std::max(peak, s.curves[dehum::kCurveRemoved][i]);
    CHECK(peak > -60.0f);
    CHECK(r.base->telemetry().curve_violations() == 0);
}

// AS Clip: the gain-reduction needle and the output readout read these
// meters (slot 0 and 1, plan native-clip): no reduction in silence or under
// the knee, a measured one once the input is driven over the ceiling, and an
// output that never passes the ceiling.
void clip_editor() {
    Rig r(make_clip());
    hints_are_coherent(*r.p, "clip");
    plugin::TelemetrySnapshot s;
    r.run(8, -200.0);
    CHECK(r.read(s));
    CHECK((s.meter_mask & 0b11u) == 0b11u);
    CHECK(s.meters[clip::kMeterGr] < 0.01f);
    r.set(clip::kInput, 12.0f);
    r.run(200, -6.0);
    CHECK(r.read(s));
    CHECK(s.meters[clip::kMeterGr] > 3.0f && std::isfinite(s.meters[clip::kMeterGr]));
    CHECK(s.meters[clip::kMeterOut] <= -0.5f);
}

// AS Sub: the Hz readout and the level bar read "track_hz" and "sub_db"; the
// readout is 0 (drawn as dashes) with nothing to follow and the note's
// frequency once the tracker has locked.
void sub_editor() {
    Rig r(make_sub());
    hints_are_coherent(*r.p, "sub");
    const UiHints* ui = r.p->ui_hints();
    std::uint32_t track = ui->meter_count, level = ui->meter_count;
    for (std::uint32_t i = 0; i < ui->meter_count; ++i) {
        if (std::strcmp(ui->meters[i].id, "track_hz") == 0) track = i;
        if (std::strcmp(ui->meters[i].id, "sub_db") == 0) level = i;
    }
    CHECK(track < ui->meter_count && level < ui->meter_count);
    if (track >= ui->meter_count || level >= ui->meter_count) return;
    plugin::TelemetrySnapshot s;
    r.run(8, -200.0);
    CHECK(r.read(s));
    CHECK(s.meters[track] == 0.0f);
    // Two seconds of an 82 Hz note at -12 dBFS.
    float l[kBlock], o[kBlock];
    const float* in[2] = {l, l};
    float* out[2] = {o, o};
    double ph = 0.0;
    const double amp = std::pow(10.0, -12.0 / 20.0);
    for (int b = 0; b < 375; ++b) {
        for (std::uint32_t i = 0; i < kBlock; ++i) {
            l[i] = static_cast<float>(amp * std::sin(ph));
            ph += 2.0 * 3.14159265358979323846 * 82.0 / kRate;
        }
        AudioBuffers io{in, out, nullptr, 2, 0, kBlock};
        r.p->process(io, nullptr, 0, Transport{});
    }
    CHECK(r.read(s));
    CHECK((s.meter_mask & ((1u << track) | (1u << level))) == ((1u << track) | (1u << level)));
    CHECK(std::fabs(s.meters[track] - 82.0f) < 2.0f);
    CHECK(s.meters[level] > -40.0f && s.meters[level] < 6.0f);
}

int main() {
    dehum_editor();
    clip_editor();
    sub_editor();
    dynamics();
    more_dynamics();
    eq_curve();
    eq_dynamic_meter();
    eq_level_meter();
    eq_level_meter_is_silent();
    spectrum_tap(make_eq(), "eq");
    spectrum_tap(make_passiveeq(), "passiveeq");
    single_writer();
    no_allocation();
    if (failures != 0) return EXIT_FAILURE;
    std::printf("native editors: ok\n");
    return EXIT_SUCCESS;
}
