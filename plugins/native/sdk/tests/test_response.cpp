// SPDX-License-Identifier: GPL-3.0-or-later
//
// ADR-0272's SDK half: the response model contract (through its fake), the
// curves a control thread publishes from it, and the spectrum tap a
// processor feeds only while an editor wants it. Nothing here may allocate
// (counted; the RTSan build also aborts inside the SONORA_RT calls).
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <new>

#include "fake_response.h"
#include "sonora/native/response_curves.h"

static int failures = 0;
#define CHECK(c)                                                              \
    do {                                                                      \
        if (!(c)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); \
            ++failures;                                                       \
        }                                                                     \
    } while (0)

namespace {
std::atomic<long> g_allocations{0};
}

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

struct Values {
    float v[fake::kParamCount] = {0.0f, 1000.0f, 6.0f, 2.0f, 1.0f, -20.0f, 4.0f};
    ParamSnapshot snap() const { return ParamSnapshot{v, fake::kParamCount}; }
};

void default_is_no_graph() {
    struct Plain final : Processor {
        const Descriptor& descriptor() const noexcept override {
            static const Descriptor d{"org.sonora.test.plain", "Plain", "EQ", 1, nullptr, 0, 1, 2, false};
            return d;
        }
        bool prepare(double, std::uint32_t, std::uint32_t) override { return true; }
        void reset() noexcept override {}
        std::uint32_t latency() const noexcept override { return 0; }
        void process(const AudioBuffers&, const ParamEvent*, std::uint32_t, const Transport&) noexcept
            SONORA_RT override {}
        float param(std::uint32_t) const noexcept override { return 0.0f; }
        bool set_param(std::uint32_t, float) noexcept SONORA_RT override { return true; }
    } plain;
    CHECK(plain.response() == nullptr);
    fake::FakeGraphProcessor p;
    CHECK(p.response() != nullptr && p.response()->kind() == ResponseKind::Frequency);
    CHECK(p.response()->spectrum());
}

void peaking_band() {
    const fake::FakeResponseModel eq(ResponseKind::Frequency);
    Values v;
    const float hz[3] = {1000.0f, 20.0f, 20000.0f};
    float db[3];
    eq.frequency(v.snap(), 48000.0, hz, db, 3, -1);
    CHECK(std::fabs(db[0] - 6.0f) < 0.01f);  // the peak is the gain
    CHECK(std::fabs(db[1]) < 0.1f && std::fabs(db[2]) < 0.5f);
    // Band bypassed: flat. Band index past the fake's one band: flat.
    v.v[fake::kBandOn] = 0.0f;
    eq.frequency(v.snap(), 48000.0, hz, db, 3, -1);
    CHECK(std::fabs(db[0]) < 1e-4f);
    GraphNode n[2];
    CHECK(eq.nodes(v.snap(), n, 2) == 1);
    CHECK(n[0].x_param == fake::kFreq && n[0].y_param == fake::kGain && n[0].wheel_param == fake::kQ &&
          n[0].bypass_param == fake::kBandOn && !n[0].active && n[0].x == 1000.0f);
    CHECK(eq.nodes(v.snap(), n, 0) == 0);
}

void compressor() {
    const fake::FakeResponseModel comp(ResponseKind::Transfer);
    Values v;
    const float in[3] = {-40.0f, -20.0f, 0.0f};
    float out[3];
    comp.transfer(v.snap(), in, out, 3);
    CHECK(out[0] == -40.0f && out[1] == -20.0f && out[2] == -15.0f);  // 4:1 above -20
}

// A short or scribbled copy never yields a non-finite curve.
void bad_snapshot() {
    const fake::FakeResponseModel eq(ResponseKind::Frequency);
    float garbage[3] = {std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity(), -1e30f};
    float sum[kResponsePoints], band[kResponsePoints];
    CHECK(evaluate_response(eq, ParamSnapshot{garbage, 3}, 48000.0, 0, sum, band));
    CHECK(evaluate_response(eq, ParamSnapshot{nullptr, 9}, 0.0, -1, sum, band));
    for (float x : sum) CHECK(std::isfinite(x));
}

void published_curves() {
    const fake::FakeResponseModel eq(ResponseKind::Frequency);
    const fake::FakeResponseModel comp(ResponseKind::Transfer);
    Values v;
    Telemetry t{Telemetry::Deferred{}};
    const long before = g_allocations.load();
    CHECK(publish_response(eq, v.snap(), 48000.0, 0, t));
    CHECK(g_allocations.load() == before);
    plugin::TelemetrySnapshot s;
    CHECK(t.read(s) && s.curve_points[0] == kResponsePoints && s.curve_points[1] == kResponsePoints);
    // The peak lands near the log-axis point closest to 1 kHz.
    float peak = -100.0f;
    for (uint32_t i = 0; i < kResponsePoints; ++i) peak = std::fmax(peak, s.curves[0][i]);
    CHECK(peak > 5.5f && peak <= 6.01f);
    // The node went out with the curves: kind, place and the params it drives.
    CHECK(s.node_count == 1 && s.nodes[0].kind == uint32_t(NodeKind::Band) && s.nodes[0].x == 1000.0f &&
          s.nodes[0].y == 6.0f && s.nodes[0].x_param == int32_t(fake::kFreq) &&
          s.nodes[0].y_param == int32_t(fake::kGain) && s.nodes[0].q_param == int32_t(fake::kQ) &&
          s.nodes[0].on_param == int32_t(fake::kBandOn) && s.nodes[0].active == 1);
    Telemetry d{Telemetry::Deferred{}};
    CHECK(publish_response(comp, v.snap(), 48000.0, -1, d));
    CHECK(d.read(s) && s.curve_points[0] == kResponsePoints && s.curve_points[1] == 0);
    CHECK(s.curves[0][0] == kTransferMinDb && s.curves[0][kResponsePoints - 1] == -15.0f);
    CHECK(s.node_count == 1 && s.nodes[0].kind == uint32_t(NodeKind::Threshold) && s.nodes[0].x == -20.0f &&
          s.nodes[0].y_param == -1);
    // Deselecting the band clears curve 1: no stale band curve is shown.
    Telemetry b{Telemetry::Deferred{}};
    CHECK(publish_response(eq, v.snap(), 48000.0, 0, b));
    CHECK(publish_response(eq, v.snap(), 48000.0, -1, b));
    CHECK(b.read(s) && s.curve_points[0] == kResponsePoints && s.curve_points[1] == 0);
    // With the host as the one writer, a curve() from process() is dropped
    // and counted, so a processor that still writes one fails its test.
    Telemetry w{Telemetry::Deferred{}};
    w.set_host_owns_curves(true);
    w.curve(0, s.curves[0], 8);
    CHECK(w.curve_violations() == 1 && !w.read(s));
    const fake::FakeResponseModel none(ResponseKind::None);
    CHECK(!publish_response(none, v.snap(), 48000.0, -1, d));
}

void spectrum_tap() {
    fake::FakeGraphProcessor p;
    p.set_param(fake::kGain, 6.0f);
    float l[256], r[256], ol[256], orr[256];
    for (int i = 0; i < 256; ++i) l[i] = r[i] = 0.5f;
    const float* in[2] = {l, r};
    float* out[2] = {ol, orr};
    AudioBuffers io{in, out, nullptr, 2, 0, 256};
    const plugin::TelemetryBlock& b = p.telemetry().block();
    const long before = g_allocations.load();
    p.process(io, nullptr, 0, Transport{});
    CHECK(b.spectrum_pre.written.load() == 0 && b.spectrum_post.written.load() == 0);  // nobody looks
    p.telemetry().set_spectrum_wanted(true);
    CHECK(p.telemetry().spectrum_wanted());
    for (int k = 0; k < 20; ++k) p.process(io, nullptr, 0, Transport{});
    CHECK(g_allocations.load() == before);
    CHECK(b.spectrum_pre.written.load() == 20 * 256 && b.spectrum_post.written.load() == 20 * 256);
    float x[4];
    uint32_t cursor = 20 * 256 - 4, lost = 0;
    CHECK(b.spectrum_post.read(cursor, x, 4, lost) == 4);
    CHECK(std::fabs(x[3] - 0.5f * std::pow(10.0f, 6.0f / 20.0f)) < 1e-5f);
}

}  // namespace

int main() {
    default_is_no_graph();
    peaking_band();
    compressor();
    bad_snapshot();
    published_curves();
    spectrum_tap();
    if (failures == 0) std::printf("native response: ok\n");
    return failures == 0 ? 0 : 1;
}
