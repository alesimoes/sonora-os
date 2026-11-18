// SPDX-License-Identifier: GPL-3.0-or-later
//
// The bundle's side of the response-publish hook (ADR-0272 amendment
// 2026-11-17) on a fake bundle: a toy processor with a ResponseModel behind
// the neutral Bridge, called through the C entry the Sonora host calls. A
// parameter change produces a published curve, an unchanged table
// publishes nothing, and no call allocates.
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <new>

#include "sonora/native/format/bridge.h"
#include "sonora/native/format/response_publisher.h"
#include "sonora/native/processor_base.h"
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

void* operator new(std::size_t n) {
    g_allocations.fetch_add(1, std::memory_order_relaxed);
    if (void* p = std::malloc(n == 0 ? 1 : n)) return p;
    throw std::bad_alloc();
}
void operator delete(void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }

namespace {

using namespace sonora;
using namespace sonora::native;
using sonora::native::format::Bridge;
using sonora::native::format::ResponsePublisher;

const ParamInfo kParams[] = {
    kBypassParam,
    {"gain", "Gain", Unit::Decibel, Taper::Linear, -24.0f, 24.0f, 0.0f, 0.0f, true, false, false, "%.1f",
     nullptr, 0},
};
enum : std::uint32_t { kGain = 1 };
const Descriptor kDesc = {"org.sonora.test.graph", "Graph test", "EQ", 1, kParams, 2, 1, 2, false};

// A shelf as flat as it gets: the whole response is the gain, band 0 is
// half of it, so a test reads which band curve 1 carries.
class Flat final : public ResponseModel {
public:
    ResponseKind kind() const noexcept override { return ResponseKind::Frequency; }
    std::uint32_t bands(const ParamSnapshot&) const noexcept override { return 1; }
    void frequency(const ParamSnapshot& p, double, const float*, float* db, std::uint32_t n,
                   int band) const noexcept override {
        const float g = p.get(kGain, 0.0f) * (band < 0 ? 1.0f : 0.5f);
        for (std::uint32_t i = 0; i < n; ++i) db[i] = g;
    }
    std::uint32_t nodes(const ParamSnapshot& p, GraphNode* out, std::uint32_t max) const noexcept override {
        if (max == 0) return 0;
        out[0] = GraphNode{};
        out[0].band = 0;
        out[0].y_param = static_cast<std::int32_t>(kGain);
        out[0].x = 1000.0f;
        out[0].y = p.get(kGain, 0.0f);
        return 1;
    }
};

class Toy : public ProcessorBase {
public:
    explicit Toy(bool graph) : ProcessorBase(kDesc), graph_(graph) {}
    const ResponseModel* response() const noexcept override { return graph_ ? &model_ : nullptr; }

protected:
    bool on_prepare() override { return true; }
    void on_reset() noexcept override {}
    void render(const float* const* in, float* const* out, const float* const*, std::uint32_t,
                std::uint32_t frames) noexcept override {
        for (std::uint32_t c = 0; c < channels(); ++c) {
            for (std::uint32_t i = 0; i < frames; ++i) out[c][i] = in[c][i];
        }
    }

private:
    bool graph_;
    Flat model_;
};

// What the host calls, through the contract's function type.
const plugin::ResponsePublishFn kHook = &ResponsePublisher::hook;

void param_change_publishes() {
    Bridge bridge(std::make_unique<Toy>(true), 2);
    auto block = std::make_unique<plugin::TelemetryBlock>();
    ResponsePublisher pub(bridge);
    CHECK(!pub.active());
    CHECK(kHook(&pub, -1) == plugin::kResponseNone);
    pub.set_block(block.get());
    pub.set_sample_rate(48000.0);
    CHECK(pub.active());

    bridge.set_value(kGain, 6.0f);
    const long before = g_allocations.load();
    // Load: the first call always publishes.
    CHECK(kHook(&pub, -1) == plugin::kResponsePublished);
    plugin::TelemetrySnapshot s;
    CHECK(block->read(s) && s.curve_points[0] == kResponsePoints && s.curve_points[1] == 0);
    CHECK(s.curves[0][0] == 6.0f && s.curves[0][kResponsePoints - 1] == 6.0f);
    CHECK(s.node_count == 1 && s.nodes[0].y == 6.0f && s.nodes[0].y_param == int32_t(kGain));
    const uint32_t seq = s.sequence;

    // Nothing moved: nothing written, the sequence stays.
    CHECK(kHook(&pub, -1) == plugin::kResponseUnchanged);
    CHECK(block->read(s) && s.sequence == seq);

    // The parameter change: a new curve.
    bridge.set_value(kGain, -3.0f);
    CHECK(kHook(&pub, -1) == plugin::kResponsePublished);
    CHECK(block->read(s) && s.sequence != seq && s.curves[0][10] == -3.0f && s.nodes[0].y == -3.0f);

    // A band selected: curve 1 carries it.
    CHECK(kHook(&pub, 0) == plugin::kResponsePublished);
    CHECK(block->read(s) && s.curve_points[1] == kResponsePoints && s.curves[1][0] == -1.5f);
    CHECK(kHook(&pub, 0) == plugin::kResponseUnchanged);
    CHECK(g_allocations.load() == before);

    // A new rate redraws even with the same values.
    pub.set_sample_rate(44100.0);
    CHECK(kHook(&pub, 0) == plugin::kResponsePublished);

    // A tempo the model ignores redraws nothing.
    pub.set_host_tempo(140.0);
    CHECK(kHook(&pub, 0) == plugin::kResponseUnchanged);
}

// A model that follows the transport's tempo: it is handed the tempo, and
// redraws when it moves (and not when it stays).
class TempoEcho final : public ResponseModel {
public:
    ResponseKind kind() const noexcept override { return ResponseKind::Frequency; }
    bool follows_host_tempo() const noexcept override { return true; }
    void frequency(const ParamSnapshot& p, double, const float*, float* db, std::uint32_t n, int) const noexcept override {
        for (std::uint32_t i = 0; i < n; ++i) db[i] = static_cast<float>(p.host_tempo_bpm);
    }
};

class TempoToy final : public ProcessorBase {
public:
    TempoToy() : ProcessorBase(kDesc) {}
    const ResponseModel* response() const noexcept override { return &model_; }

protected:
    bool on_prepare() override { return true; }
    void on_reset() noexcept override {}
    void render(const float* const* in, float* const* out, const float* const*, std::uint32_t,
                std::uint32_t frames) noexcept override {
        for (std::uint32_t c = 0; c < channels(); ++c)
            for (std::uint32_t i = 0; i < frames; ++i) out[c][i] = in[c][i];
    }

private:
    TempoEcho model_;
};

void host_tempo_reaches_the_model() {
    Bridge bridge(std::make_unique<TempoToy>(), 2);
    auto block = std::make_unique<plugin::TelemetryBlock>();
    ResponsePublisher pub(bridge);
    pub.set_block(block.get());
    pub.set_sample_rate(48000.0);
    plugin::TelemetrySnapshot s;
    CHECK(kHook(&pub, -1) == plugin::kResponsePublished);
    CHECK(block->read(s) && s.curves[0][0] == 0.0f);  // no host tempo: 0
    pub.set_host_tempo(96.0);
    CHECK(kHook(&pub, -1) == plugin::kResponsePublished);
    CHECK(block->read(s) && s.curves[0][0] == 96.0f);
    CHECK(kHook(&pub, -1) == plugin::kResponseUnchanged);
    pub.set_host_tempo(0.0);  // the host stopped giving one
    CHECK(kHook(&pub, -1) == plugin::kResponsePublished);
    CHECK(block->read(s) && s.curves[0][0] == 0.0f);
}

void no_model_no_hook() {
    Bridge bridge(std::make_unique<Toy>(false), 2);
    auto block = std::make_unique<plugin::TelemetryBlock>();
    ResponsePublisher pub(bridge);
    pub.set_block(block.get());
    CHECK(!pub.active());
    CHECK(kHook(&pub, -1) == plugin::kResponseNone);
    CHECK(kHook(nullptr, -1) == plugin::kResponseNone);
    plugin::TelemetrySnapshot s;
    CHECK(!block->read(s) || s.curve_points[0] == 0);
}

}  // namespace

int main() {
    param_change_publishes();
    no_model_no_hook();
    host_tempo_reaches_the_model();
    if (failures == 0) std::printf("native_format_response: ok\n");
    return failures == 0 ? 0 : 1;
}
