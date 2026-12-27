// SPDX-License-Identifier: GPL-3.0-or-later
//
// The console (ADR-0389; plan section 7, rows 1 to 5): neutral, each stage
// equal to the processor it is, bypass that moves nothing, one output whatever
// the block size, one latency per quality, the macros and the telemetry.
#include <cstring>
#include <string>

#include "m2_test.h"
#include "routes.h"
#include "sonora/native/mastering2.h"
#include "sonora/native/processor_base.h"

using namespace m2_test;
using namespace sonora::native;
namespace m2 = sonora::native::mastering2;

namespace {

std::uint32_t index_of(const char* id) {
    const Descriptor& d = mastering2_descriptor();
    for (std::uint32_t i = 0; i < d.param_count; ++i)
        if (std::strcmp(d.params[i].id, id) == 0) return i;
    CHECK(false, "no parameter '%s'", id);
    return 0;
}

using Settings = std::vector<std::pair<const char*, float>>;

std::unique_ptr<Processor> console(const Settings& s, double fs = 48000.0, std::uint32_t max_frames = 128,
                                   std::uint32_t channels = 2) {
    auto p = make_mastering2();
    for (const auto& kv : s) p->set_param(index_of(kv.first), kv.second);
    CHECK(p->prepare(fs, max_frames, channels));
    return p;
}

void neutral() {
    for (const double fs : {44100.0, 48000.0, 96000.0}) {
        for (const float quality : {0.0f, 1.0f}) {
            auto p = console({{"quality", quality}}, fs);
            const Chans x = noise(static_cast<std::size_t>(fs), 0.2, 21u);
            const Chans y = render(*p, x);
            const double w = max_diff(y, x, p->latency());
            CHECK(w < 1e-5, "%g Hz, quality %g: %g", fs, double(quality), w);
        }
    }
    auto mono = console({}, 48000.0, 128, 1);
    const Chans x = noise(48000, 0.2, 22u, 1);
    const Chans y = render(*mono, x);
    CHECK(max_diff(y, x, mono->latency()) < 1e-5, "mono");
}

// Row 2: a stage inside the console is the processor alone.
void each_stage_is_its_processor() {
    const struct {
        std::uint32_t stage;
        Settings set;
    } cases[] = {
        {m2::kStageInput, {{"s01_trim", -3.0f}}},
        {m2::kStageEq, {{"s03_low_gain", 4.0f}, {"s03_bell2_freq", 900.0f}, {"s03_bell2_gain", -5.0f}}},
        {m2::kStageDeess, {{"s04_threshold", -40.0f}, {"s04_range", 9.0f}}},
        {m2::kStageLowEnd, {{"s05_level", 100.0f}, {"s05_hit", 3.0f}, {"s05_harmonics", 40.0f}}},
        {m2::kStageTonal, {{"s06_lf_boost", 5.0f}, {"s06_lf_freq", 1.0f}, {"s06_hf_boost", 3.0f}}},
        {m2::kStageGlue, {{"s07_auto", 0.0f}, {"s07_threshold", -30.0f}, {"s07_ratio", 1.0f}}},
        {m2::kStageMultiband, {{"s08_b2_threshold", -40.0f}, {"s08_b2_ratio", 3.0f}}},
        {m2::kStageColour, {{"s09_drive", 12.0f}, {"s09_mix", 60.0f}}},
        {m2::kStageTransient, {{"s10_attack", 6.0f}, {"s10_sustain", -4.0f}}},
        {m2::kStageImage, {{"s11_width_high", 160.0f}, {"s11_width_low", 20.0f}}},
        {m2::kStageClip, {{"s12_drive", 9.0f}}},
    };
    const Chans x = noise(48000, 0.35, 31u);
    for (const auto& c : cases) {
        Settings set = c.set;
        std::string on = "s00_on";
        on[1] = static_cast<char>('0' + (c.stage + 1) / 10);
        on[2] = static_cast<char>('0' + (c.stage + 1) % 10);
        set.push_back({on.c_str(), 1.0f});
        set.push_back({"s13_on", 0.0f});
        auto con = console(set);

        auto alone = m2::make_stage_processor(c.stage);
        m2::configure_stage(c.stage, *alone, false);
        for (std::uint32_t i = 0; i < m2::kRouteCount; ++i) {
            if (m2::kRoutes[i].stage == c.stage) alone->set_param(m2::kRoutes[i].sub, con->param(m2::kRouteBase + i));
        }
        CHECK(alone->prepare(48000.0, 128, 2));
        // What stands ahead of it in the chain delays its input, and a stage
        // that works by the block or a control clock sees other blocks then:
        // alone, it is given the same delay.
        std::size_t ahead = 0;
        for (std::uint32_t s = 0; s < c.stage; ++s) {
            auto p = m2::make_stage_processor(s);
            if (p == nullptr) continue;
            m2::configure_stage(s, *p, false);
            CHECK(p->prepare(48000.0, 128, 2));
            ahead += p->latency();
        }
        Chans late = zeros(x[0].size());
        for (std::size_t ch = 0; ch < 2; ++ch) {
            std::copy(x[ch].begin(), x[ch].end() - static_cast<std::ptrdiff_t>(ahead), late[ch].begin() + static_cast<std::ptrdiff_t>(ahead));
        }
        const Chans a = render(*con, x), b = render(*alone, late);
        const double w = max_diff(a, b, con->latency() - alone->latency() - ahead);
        CHECK(w < 1e-4, "stage %u: %g", c.stage + 1, w);
        // The setting is heard at all, or the comparison proves nothing.
        CHECK(max_diff(b, late, alone->latency()) > 1e-3, "stage %u does nothing", c.stage + 1);
    }
}

void one_output_for_any_block_size() {
    const Settings set = {{"s03_on", 1.0f}, {"s05_on", 1.0f},  {"s07_on", 1.0f}, {"s07_threshold", -30.0f},
                          {"s09_on", 1.0f}, {"s11_on", 1.0f},  {"s12_on", 1.0f}, {"s13_drive", 6.0f}};
    const Chans x = noise(48000, 0.5, 41u);
    const std::vector<Ev> events = {{10007, index_of("s03_bell1_gain"), -6.0f},
                                    {15001, index_of("s08_on"), 1.0f},
                                    {21013, index_of("m_loud"), 50.0f},
                                    {30011, index_of("s09_on"), 0.0f}};
    auto ref = console(set, 48000.0, 128);
    const Chans want = render(*ref, x, 128, events);
    for (const std::uint32_t block : {32u, 100u, 512u, 4096u}) {
        auto p = console(set, 48000.0, block);
        const Chans y = render(*p, x, block, events);
        CHECK(max_diff(y, want, 0) == 0.0, "blocks of %u differ", block);
    }
    auto p = console(set, 48000.0, 128);
    CHECK(max_diff(render(*p, x, 128, events, true), want, 0) == 0.0, "offline differs from real time");
}

void one_latency_per_quality() {
    for (const double fs : {44100.0, 48000.0, 88200.0, 96000.0}) {
        std::uint32_t lat[2] = {0, 0};
        for (int q = 0; q < 2; ++q) {
            lat[q] = console({{"quality", static_cast<float>(q)}}, fs)->latency();
            for (std::uint32_t s = 0; s < m2::kStages; ++s) {
                auto p = make_mastering2();
                p->set_param(m2::kQuality, static_cast<float>(q));
                p->set_param(m2::stage_on(s), 1.0f - p->param(m2::stage_on(s)));
                CHECK(p->prepare(fs, 128, 2));
                CHECK(p->latency() == lat[q], "stage %u switched: %u against %u", s + 1, p->latency(), lat[q]);
            }
        }
        CHECK(lat[1] > lat[0], "high quality has the linear-phase multiband");
    }
}

// A macro moves its stage while the stage is off, and only by itself.
void macros() {
    const Chans x = noise(96000, 0.1, 51u);
    auto plain = console({});
    auto bright = console({{"m_bright", 100.0f}, {"s03_bell1_gain", -12.0f}});
    const Chans a = render(*plain, x), b = render(*bright, x);
    const auto gain_at = [&](double hz) {
        double pa = 0.0, pb = 0.0;
        for (int k = 0; k < 40; ++k) {
            const double f = hz * (0.95 + 0.0025 * k);
            pa += tone_power(a[0], 48000.0, f, 48000, 96000);
            pb += tone_power(b[0], 48000.0, f, 48000, 96000);
        }
        return db(pb / pa);
    };
    CHECK(std::fabs(gain_at(18000.0) - 4.0) < 0.9, "+100 %% gives %.2f dB at 18 kHz", gain_at(18000.0));
    CHECK(std::fabs(gain_at(250.0)) < 0.3, "the bell of a stage that is off is heard: %.2f dB", gain_at(250.0));
}

// Switching stages while a tone plays never steps it.
void switching_is_clean() {
    const std::size_t n = 48000 * 3;
    Chans x = zeros(n);
    for (std::size_t i = 0; i < n; ++i) x[0][i] = x[1][i] = static_cast<float>(0.2 * std::sin(2.0 * kPi * 100.0 * i / 48000.0));
    auto p = console({{"s03_low_gain", 3.0f}, {"s07_threshold", -30.0f}});
    std::vector<Ev> events;
    std::uint64_t at = 9600;
    for (const char* id : {"s03_on", "s05_on", "s07_on", "s08_on", "s11_on", "s12_on"}) {
        events.push_back({at, index_of(id), 1.0f});
        at += 7200;
    }
    for (const char* id : {"s03_on", "s05_on", "s07_on", "s08_on", "s11_on", "s12_on"}) {
        events.push_back({at, index_of(id), 0.0f});
        at += 7200;
    }
    const Chans y = render(*p, x, 128, events);
    double worst = 0.0;  // second difference: 0.2 (2 pi 100 / fs)^2 = 3.4e-5 for the tone itself
    for (std::size_t i = 4802; i < n; ++i) {
        worst = std::max(worst, std::fabs(double(y[0][i]) - 2.0 * y[0][i - 1] + y[0][i - 2]));
    }
    CHECK(worst < 1.5e-3, "second difference %g", worst);
}

void telemetry() {
    auto p = console({{"s03_on", 1.0f}, {"s03_low_gain", 12.0f}, {"s13_drive", 12.0f}});
    const Chans x = noise(48000 * 4, 0.5, 61u);
    render(*p, x);
    auto* base = dynamic_cast<ProcessorBase*>(p.get());
    CHECK(base != nullptr);
    if (base == nullptr) return;
    sonora::plugin::TelemetrySnapshot s;
    CHECK(base->telemetry().read(s));
    CHECK(s.meters[m2::kMeterGr] > 1.0f, "limiter reduction %g", double(s.meters[m2::kMeterGr]));
    CHECK(s.meters[m2::kMeterTruePeak] <= -0.9f && s.meters[m2::kMeterTruePeak] > -2.0f, "%g dBTP",
          double(s.meters[m2::kMeterTruePeak]));
    CHECK(std::fabs(s.meters[m2::kMeterToTarget] - (-14.0f - s.meters[m2::kMeterIntegrated])) < 0.01f);
    for (std::uint32_t c = 0; c < m2::kCurveCount; ++c) CHECK(s.curve_points[c] >= 2, "curve %u", c);
    CHECK(s.curves[m2::kCurveReduction][m2::kStageLimiter] > 1.0f);
    CHECK(s.curves[m2::kCurveChange][m2::kStageGlue] == 0.0f, "a bypassed stage changes nothing");
}

}  // namespace

int main() {
    neutral();
    each_stage_is_its_processor();
    one_output_for_any_block_size();
    one_latency_per_quality();
    macros();
    switching_is_clean();
    telemetry();
    return finish("mastering2 console");
}
