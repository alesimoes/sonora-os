// SPDX-License-Identifier: GPL-3.0-or-later
//
// What Tonal Trim tells its editor (ADR-0345 section 3, plan section 14, F2):
//   1. the frame is a function of the core's state: applied == gains(0),
//      excess == excess(0) (clamped), sat and trim_rms recomputed apart;
//   2. the processor publishes it once per block through the telemetry block
//      (curves 0/1 of 24 points, meters in/out/sat/trim_rms/ab_comp/ref_low/ref_high) and what
//      it publishes is consistent with itself and with the Range control;
//   3. publishing allocates nothing on the audio thread (operator new
//      counted around process());
//   4. the generated descriptor.json names only ids the processor has, and
//      carries the trim layout.
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <new>
#include <string>
#include <vector>

#include "check.h"
#include "sonora/json/json.h"
#include "sonora/native/processor_base.h"
#include "sonora/native/state.h"
#include "sonora/native/tonaltrim.h"
#include "sonora/native/tonaltrim_telemetry.h"
#include "sonora/plugin/telemetry.h"
#include "sonora/tonaltrim/core.h"

using namespace sonora::native;
namespace tt = sonora::tonaltrim;
namespace ui = sonora::native::tonaltrim_ui;
using namespace sonora::native::tonaltrim_params;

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

// Pink-ish noise (Kellet), scaled to `dbfs` RMS.
Chans pink(double seconds, double dbfs, std::uint32_t seed) {
    const auto n = static_cast<std::size_t>(seconds * kFs);
    Chans x(2, std::vector<float>(n));
    std::uint32_t s = seed;
    for (auto& ch : x) {
        double b0 = 0, b1 = 0, b2 = 0, b3 = 0, b4 = 0, b5 = 0, b6 = 0, sum2 = 0;
        for (std::size_t i = 0; i < n; ++i) {
            s = s * 1664525u + 1013904223u;
            const double w = (s >> 8) * (1.0 / 8388608.0) - 1.0;
            b0 = 0.99886 * b0 + w * 0.0555179;
            b1 = 0.99332 * b1 + w * 0.0750759;
            b2 = 0.96900 * b2 + w * 0.1538520;
            b3 = 0.86650 * b3 + w * 0.3104856;
            b4 = 0.55000 * b4 + w * 0.5329522;
            b5 = -0.7616 * b5 - w * 0.0168980;
            const double v = b0 + b1 + b2 + b3 + b4 + b5 + b6 + w * 0.5362;
            b6 = w * 0.115926;
            ch[i] = static_cast<float>(v);
            sum2 += v * v;
        }
        const double k = std::pow(10.0, dbfs / 20.0) / std::sqrt(sum2 / static_cast<double>(n));
        for (float& v : ch) v = static_cast<float>(v * k);
    }
    return x;
}

// Frame against the core, which runs the same signal with a steep tilt as
// its target so that bands pin at the ceiling.
int test_frame_equals_core(const Chans& x) {
    tt::TonalTrimCore core;
    CHECK(core.prepare(kFs, 2, tt::Quality::Live));
    tt::Params p;
    p.depth = 1.0;
    p.range_db = 1.0;
    for (std::uint32_t b = 0; b < tt::kBands; ++b) p.target_db[b] = (static_cast<double>(b) - 12.0) * 0.8;
    core.set_params(p);
    std::vector<std::vector<float>> y = x;
    for (std::size_t pos = 0; pos + kBlock <= x[0].size(); pos += kBlock) {
        const float* in[2] = {&x[0][pos], &x[1][pos]};
        float* out[2] = {&y[0][pos], &y[1][pos]};
        core.process(in, out, kBlock);
    }
    ui::Frame f;
    ui::make_frame(core, p.range_db, f);
    double sum2 = 0.0, peak = 0.0;
    std::uint32_t pinned = 0;
    for (std::uint32_t b = 0; b < tt::kBands; ++b) {
        const double g = core.gains(0)[b];
        CHECK(f.applied[b] == static_cast<float>(g));
        const double e = std::fmax(-12.0, std::fmin(12.0, core.excess(0)[b]));
        CHECK(f.excess[b] == static_cast<float>(e));
        sum2 += g * g;
        peak = std::fmax(peak, std::fabs(g));
        if (std::fabs(g) >= p.range_db - 0.05) ++pinned;
    }
    CHECK(peak > 0.5);  // the signal is being trimmed
    CHECK(pinned > 0);  // and the tilt does reach the ceiling
    CHECK(std::fabs(f.trim_rms_db - std::sqrt(sum2 / tt::kBands)) < 1e-5);
    CHECK(std::fabs(f.sat_percent - 100.0 * pinned / tt::kBands) < 1e-4);
    return 0;
}

struct Run {
    std::unique_ptr<Processor> p;
    sonora::plugin::TelemetrySnapshot snap;
};

// Processor has no telemetry(); the region lives on ProcessorBase.
sonora::native::Telemetry& telemetry_of(const Run& r) {
    auto* base = dynamic_cast<sonora::native::ProcessorBase*>(r.p.get());
    if (!base) std::abort();
    return base->telemetry();
}

// Drives the processor with blocks of kBlock and reads the telemetry after
// the last one, as an editor does.
bool drive(Run& r, const Chans& x, long& allocations) {
    Chans y(2, std::vector<float>(x[0].size()));
    const Transport tr;
    for (std::size_t pos = 0; pos + kBlock <= x[0].size(); pos += kBlock) {
        const float* in[2] = {&x[0][pos], &x[1][pos]};
        float* out[2] = {&y[0][pos], &y[1][pos]};
        const AudioBuffers io{in, out, nullptr, 2, 0, kBlock};
        g_counting.store(true);
        r.p->process(io, nullptr, 0, tr);
        g_counting.store(false);
    }
    allocations = g_allocations.load();
    return telemetry_of(r).read(r.snap);
}

Run make(float range, float match) {
    Run r;
    r.p = make_tonaltrim();
    if (!r.p->prepare(kFs, kBlock, 2)) std::abort();
    r.p->set_param(kDepth, 100.0f);
    r.p->set_param(kRange, range);
    r.p->set_param(kTarget, 1.0f);  // Warm
    r.p->set_param(kMatch, match);
    return r;
}

int test_published(const Chans& x) {
    Run r = make(0.5f, 0.0f);
    long allocs = 0;
    CHECK(drive(r, x, allocs));
    CHECK(allocs == 0);  // RT: publishing allocates nothing
    const auto& s = r.snap;
    CHECK(s.curve_points[ui::kCurveApplied] == ui::kPoints);
    CHECK(s.curve_points[ui::kCurveExcess] == ui::kPoints);
    for (std::uint32_t m = 0; m < ui::kMeterCount; ++m) CHECK((s.meter_mask >> m) & 1u);
    double sum2 = 0.0, peak = 0.0;
    std::uint32_t pinned = 0;
    for (std::uint32_t b = 0; b < ui::kPoints; ++b) {
        const float g = s.curves[ui::kCurveApplied][b];
        CHECK(std::isfinite(g) && std::fabs(g) <= 0.5f + 1e-4f);  // Range is a hard ceiling
        CHECK(std::isfinite(s.curves[ui::kCurveExcess][b]));
        sum2 += static_cast<double>(g) * g;
        peak = std::fmax(peak, std::fabs(g));
        if (std::fabs(g) >= 0.5 - ui::kSatMarginDb) ++pinned;
    }
    CHECK(peak > 0.1);  // pink against a warm tilt is corrected
    CHECK(std::fabs(s.meters[ui::kMeterTrimRms] - std::sqrt(sum2 / ui::kPoints)) < 1e-5);
    CHECK(std::fabs(s.meters[ui::kMeterSat] - 100.0 * pinned / ui::kPoints) < 1e-4);
    CHECK(s.meters[ui::kMeterAbComp] == 0.0f);  // match is off
    CHECK(s.meters[ui::kMeterRefLow] == 0.0f && s.meters[ui::kMeterRefHigh] == 0.0f);
    CHECK(s.meters[ui::kMeterIn] > -60.0f && s.meters[ui::kMeterIn] < 6.0f);
    CHECK(s.meters[ui::kMeterOut] > -60.0f && s.meters[ui::kMeterOut] < 6.0f);
    return 0;
}

int test_ab_comp_and_silence(const Chans& x) {
    Run r = make(3.0f, 1.0f);
    long allocs = 0;
    CHECK(drive(r, x, allocs));
    const float comp = r.snap.meters[ui::kMeterAbComp];
    CHECK(std::isfinite(comp) && std::fabs(comp) <= 4.0f);
    // Silence: every curve and meter is a finite zero, never stale or NaN.
    Run q = make(3.0f, 0.0f);
    const Chans z(2, std::vector<float>(static_cast<std::size_t>(kFs), 0.0f));
    CHECK(drive(q, z, allocs));
    for (std::uint32_t b = 0; b < ui::kPoints; ++b) CHECK(q.snap.curves[ui::kCurveApplied][b] == 0.0f);
    CHECK(q.snap.meters[ui::kMeterSat] == 0.0f && q.snap.meters[ui::kMeterTrimRms] == 0.0f);
    CHECK(telemetry_of(q).rejected() == 0);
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

int test_descriptor() {
    auto p = make_tonaltrim();
    const std::string text = descriptor_json(p->descriptor(), nullptr, 0, p->files(), p->ui_hints());
    sonora::json::Value d;
    sonora::json::Error err;
    CHECK(sonora::json::parse(text, d, err));
    const auto* layout = d.find("layout");
    CHECK(layout != nullptr);
    CHECK(layout->find("kind")->text() == "trim");
    const auto* params = d.find("params");
    for (const char* k : {"depth", "range", "low", "high"}) CHECK(has_id(params, layout->find(k)->text()));
    CHECK(layout->find("ceiling") == nullptr);
    CHECK(has_id(d.find("curves"), layout->find("applied_curve")->text()));
    CHECK(has_id(d.find("curves"), layout->find("excess_curve")->text()));
    CHECK(has_id(d.find("meters"), layout->find("sat_meter")->text()));
    CHECK(has_id(d.find("meters"), layout->find("rms_meter")->text()));
    CHECK(has_id(d.find("files"), layout->find("target_slot")->text()));
    std::int64_t bars = 0;
    CHECK(layout->find("bars")->to_int64(bars) && bars == ui::kPoints);
    // Slots are the order of the tables.
    const auto& m = d.find("meters")->items();
    CHECK(m.size() == ui::kMeterCount);
    const char* ids[] = {"in", "out", "sat", "trim_rms", "ab_comp", "ref_low", "ref_high"};
    for (std::uint32_t i = 0; i < ui::kMeterCount; ++i) CHECK(m[i].find("id")->text() == ids[i]);
    const auto& c = d.find("curves")->items();
    CHECK(c.size() == ui::kCurveCount && c[0].find("id")->text() == "applied" && c[1].find("id")->text() == "excess");
    // Every ParamHint names a parameter of the table.
    for (std::uint32_t i = 0; i < p->ui_hints()->param_count; ++i) CHECK(has_id(params, p->ui_hints()->params[i].id));
    return 0;
}

}  // namespace

int main() {
    const char* q = std::getenv("SONORA_DSP_QUICK");
    const Chans x = pink(q != nullptr && q[0] == '1' ? 4.0 : 8.0, -18.0, 7);
    int r = 0;
    r = r != 0 ? r : test_frame_equals_core(x);
    r = r != 0 ? r : test_published(x);
    r = r != 0 ? r : test_ab_comp_and_silence(x);
    r = r != 0 ? r : test_descriptor();
    if (r == 0) std::printf("test_native_tonaltrim_ui: pass\n");
    return r;
}
