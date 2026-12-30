// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Amp with "head_on" off plays what AS Cab played: every response (own,
// built-in or loaded, trimmed and normalised; the older six; a shape), both
// cuts, a response handed over while the audio runs, and a head with its
// response replaced. Nothing is allocated in process().
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <new>
#include <string>
#include <utility>
#include <vector>

#include "sonora/native/amp.h"
#include "sonora/native/cab.h"
#include "sonora/native/response.h"
#include "sonora/native/state.h"

namespace {
std::atomic<long> g_allocations{0};
}
void* operator new(std::size_t n) {
    g_allocations.fetch_add(1, std::memory_order_relaxed);
    if (void* p = std::malloc(n > 0 ? n : 1)) return p;
    throw std::bad_alloc();
}
void operator delete(void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            return 1;                                                            \
        }                                                                        \
    } while (0)

namespace {

using namespace sonora::native;
using Chans = std::vector<std::vector<float>>;
using Settings = std::vector<std::pair<const char*, float>>;

constexpr std::uint32_t kBlock = 128;
constexpr double kFs = 48000.0;

std::uint32_t index_of(const Processor& p, const char* id) {
    const Descriptor& d = p.descriptor();
    for (std::uint32_t i = 0; i < d.param_count; ++i)
        if (std::strcmp(d.params[i].id, id) == 0) return i;
    std::fprintf(stderr, "no parameter %s\n", id);
    std::exit(1);
}

void adjust(Processor& p, const Settings& s) {
    for (const auto& [id, v] : s) p.set_param(index_of(p, id), v);
}

// A response with near-silence before it, so trim and normalise both act.
std::vector<float> response(std::uint32_t seed) {
    std::vector<float> h(1600, 0.0f);
    std::uint32_t r = seed;
    for (std::size_t n = 200; n < h.size(); ++n) {
        r = r * 1664525u + 1013904223u;
        h[n] = static_cast<float>((static_cast<double>(r >> 8) / 8388608.0 - 1.0) * 0.2 *
                                  std::exp(-static_cast<double>(n - 200) / 120.0));
    }
    return h;
}

Chans noise(std::size_t frames, std::uint32_t channels) {
    Chans x(channels, std::vector<float>(frames));
    std::uint32_t r = 7u;
    for (auto& c : x)
        for (float& v : c) {
            r = r * 1664525u + 1013904223u;
            v = static_cast<float>(0.25 * (static_cast<double>(r >> 8) / 8388608.0 - 1.0));
        }
    return x;
}

Chans render(Processor& p, const Chans& x, const ParamEvent* first = nullptr, std::uint32_t events = 0) {
    Chans y(x.size(), std::vector<float>(x[0].size()));
    long inside = 0;
    for (std::size_t at = 0; at < x[0].size(); at += kBlock) {
        const float* in[2] = {x[0].data() + at, x[x.size() - 1].data() + at};
        float* out[2] = {y[0].data() + at, y[y.size() - 1].data() + at};
        const auto n = static_cast<std::uint32_t>(std::min<std::size_t>(kBlock, x[0].size() - at));
        const AudioBuffers io{in, out, nullptr, static_cast<std::uint32_t>(x.size()), 0, n};
        const long before = g_allocations.load();
        p.process(io, at == 0 ? first : nullptr, at == 0 ? events : 0, Transport{});
        inside += g_allocations.load() - before;
    }
    if (inside != 0) {
        std::fprintf(stderr, "FAIL process() allocated %ld times\n", inside);
        std::exit(1);
    }
    return y;
}

// Largest difference from `from` on, against the peak of `b`; `a` is `lag` late.
double apart(const Chans& a, const Chans& b, std::size_t lag, std::size_t from = 0) {
    double m = 0.0, top = 1e-30;
    for (std::size_t c = 0; c < b.size(); ++c)
        for (std::size_t n = lag + from; n < b[c].size(); ++n) {
            m = std::max(m, static_cast<double>(std::fabs(a[c][n] - b[c][n - lag])));
            top = std::max(top, static_cast<double>(std::fabs(b[c][n - lag])));
        }
    return m / top;
}

std::unique_ptr<Amp> amp_at(const Settings& s, const std::vector<float>* ir = nullptr, double fs = kFs,
                            std::uint32_t channels = 2) {
    auto p = make_amp_plugin();
    p->set_budget(amp::Budget{1e12, 1e12});
    adjust(*p, s);
    if (ir != nullptr && p->load_ir(ir->data(), ir->size(), 44100.0) != Amp::LoadResult::Ok) std::exit(1);
    if (!p->prepare(fs, kBlock, channels)) std::exit(1);
    return p;
}

std::unique_ptr<Cab> cab_at(const Settings& s, const std::vector<float>* ir = nullptr, double fs = kFs,
                            std::uint32_t channels = 2) {
    auto p = make_cab_builtin();
    adjust(*p, s);
    if (ir != nullptr && p->load_ir(ir->data(), ir->size(), 44100.0) != Cab::LoadResult::Ok) std::exit(1);
    if (!p->prepare(fs, kBlock, channels)) std::exit(1);
    return p;
}

int same(const char* name, const Settings& amp_settings, const Settings& cab_settings, const std::vector<float>* ir,
         double fs = kFs, std::uint32_t channels = 2) {
    Settings a = amp_settings;
    a.push_back({"head_on", 0.0f});
    auto amp = amp_at(a, ir, fs, channels);
    auto cab = cab_at(cab_settings, ir, fs, channels);
    const Chans x = noise(static_cast<std::size_t>(0.3 * fs), channels);
    const double d = apart(render(*amp, x), render(*cab, x), amp->latency());
    std::printf("%-26s %.0f Hz %u ch: against AS Cab %.2e of peak\n", name, fs, channels, d);
    CHECK(d < 1e-6);
    return 0;
}

int appended() {
    auto p = make_amp_plugin();
    const Descriptor& d = p->descriptor();
    CHECK(index_of(*p, "cab_box") == 48 && index_of(*p, "cab_normalise") == d.param_count - 1);
    CHECK(d.params[48].def == 0.0f && d.params[48].max == 7.0f);
    return 0;
}

int matches_the_cabinet() {
    const auto ir = response(3);
    CHECK(same("built-in", {{"cab_box", 1}}, {}, nullptr) == 0);
    CHECK(same("loaded", {{"cab_box", 1}}, {}, &ir) == 0);
    CHECK(same("loaded trim normalise", {{"cab_box", 1}, {"cab_trim", 1}, {"cab_normalise", 1}},
               {{"trim", 1}, {"normalise", 1}}, &ir) == 0);
    CHECK(same("loaded with cuts", {{"cab_box", 1}, {"cab_low_cut", 90}, {"cab_high_cut", 7000}},
               {{"low_cut", 90}, {"high_cut", 7000}}, &ir, 44100.0, 1) == 0);
    for (int older = 1; older <= 6; ++older) {
        const Settings amp = {{"cab_box", static_cast<float>(older + 1)}, {"cab_mic", 2}, {"cab_position", 2},
                              {"cab_low_cut", 60}, {"cab_high_cut", 9000}};
        const Settings cab = {{"cabinet", static_cast<float>(older)}, {"mic", 1}, {"position", 2},
                              {"low_cut", 60}, {"high_cut", 9000}};
        CHECK(same("older", amp, cab, nullptr) == 0);
    }
    CHECK(same("shape with cuts", {{"cab_shape", 2}, {"cab_speaker", 2}, {"cab_mic", 2}, {"cab_low_cut", 100},
                                   {"cab_high_cut", 8000}},
               {{"cabinet", 8}, {"speaker", 2}, {"mic", 1}, {"position", 1}, {"distance", 2.5}, {"low_cut", 100},
                {"high_cut", 8000}},
               nullptr, 96000.0, 1) == 0);
    return 0;
}

// A response loaded while it plays is taken over, then matches one loaded
// before prepare().
int hands_over_live() {
    const auto first = response(3), second = response(11);
    auto p = amp_at({{"head_on", 0}, {"cab_box", 1}}, &first);
    const Chans x = noise(24000, 2);
    render(*p, x);
    CHECK(p->load_ir(second.data(), second.size(), 44100.0) == Amp::LoadResult::Ok);
    const Chans y = render(*p, x);
    auto fresh = amp_at({{"head_on", 0}, {"cab_box", 1}}, &second);
    render(*fresh, x);
    CHECK(apart(y, render(*fresh, x), 0, 4800) < 1e-6);
    CHECK(p->load_ir(nullptr, 8, 44100.0) == Amp::LoadResult::Refused);
    return 0;
}

// A voice with no cabinet of its own and its head on never plays the loaded
// response: a second load must still be taken, not answered Busy.
int loads_while_resting(float voice) {
    const auto first = response(3), second = response(11);
    auto p = amp_at({{"voice", voice}, {"cab_box", 1}}, &first);
    const Chans x = noise(4800, 2);
    render(*p, x);
    CHECK(p->load_ir(second.data(), second.size(), 44100.0) == Amp::LoadResult::Ok);
    render(*p, x);
    CHECK(p->load_ir(first.data(), first.size(), 44100.0) == Amp::LoadResult::Ok);
    render(*p, x);
    CHECK(p->load_ir(second.data(), second.size(), 44100.0) == Amp::LoadResult::Ok);
    render(*p, x);
    // Head off, the last one loaded is what plays.
    p->set_param(amp::kHeadOn, 0.0f);
    p->reset();
    auto fresh = amp_at({{"voice", voice}, {"cab_box", 1}, {"head_on", 0}}, &second);
    const Chans y = render(*p, x);
    CHECK(apart(y, render(*fresh, x), 0) < 1e-6);
    return 0;
}

// Head off, on again long enough to rest the cabinet, then off into silence:
// what was in a long response before is not played again.
int no_stale_tail(float voice, bool jump) {
    std::vector<float> ir(22050);  // 0.5 s, far past the switch's tail
    const auto h = response(3);
    for (std::size_t n = 0; n < ir.size(); ++n)
        ir[n] = h[200 + n % 1400] * static_cast<float>(std::exp(-static_cast<double>(n) / 8000.0));
    auto p = amp_at({{"voice", voice}, {"cab_box", 1}, {"head_on", 0}}, &ir);
    render(*p, noise(24000, 2));
    const Chans silence(2, std::vector<float>(24000, 0.0f));
    const ParamEvent on{0, amp::kHeadOn, 1.0f}, off{0, amp::kHeadOn, 0.0f};
    if (jump) p->set_param(amp::kHeadOn, 1.0f);
    render(*p, silence, &on, jump ? 0 : 1);
    if (jump) p->set_param(amp::kHeadOn, 0.0f);
    const Chans y = render(*p, silence, &off, jump ? 0 : 1);
    double peak = 0.0;
    // Past the crossfade out of the amplifier, whose own idle noise it carries.
    for (const auto& c : y)
        for (std::size_t n = 2400; n < c.size(); ++n) peak = std::max(peak, static_cast<double>(std::fabs(c[n])));
    std::printf("voice %.0f, %s: tail after a rest %.2e\n", voice, jump ? "set" : "event", peak);
    CHECK(peak < 1e-4);
    return 0;
}

// The cuts follow automation on both kinds of cabinet, without allocating.
int cuts_move(float box) {
    auto p = amp_at({{"head_on", 0}, {"cab_box", box}});
    const Chans x = noise(24000, 2);
    const Chans open = render(*p, x);
    p->reset();
    const ParamEvent e[2] = {{0, amp::kCabLowCut, 300.0f}, {0, amp::kCabHighCut, 3000.0f}};
    const Chans cut = render(*p, x, e, 2);
    CHECK(apart(cut, open, 0, 4800) > 0.05);
    auto want = amp_at({{"head_on", 0}, {"cab_box", box}, {"cab_low_cut", 300}, {"cab_high_cut", 3000}});
    CHECK(apart(cut, render(*want, x), 0, 9600) < 1e-3);
    return 0;
}

int heads_take_a_response() {
    const auto ir = response(3);
    auto shape = amp_at({{"voice", 5}}), own = amp_at({{"voice", 5}, {"cab_box", 1}}, &ir);
    CHECK(shape->latency() == own->latency() && own->notice().empty());
    const Chans x = noise(24000, 2);
    CHECK(apart(render(*own, x), render(*shape, x), 0, 4800) > 0.05);
    return 0;
}

// The panel draws the older cabinets and their cuts, and no line for a file.
int curve() {
    auto p = amp_at({{"head_on", 0}, {"cab_box", 5}});
    std::vector<float> values(p->descriptor().param_count);
    const float hz[2] = {1000.0f, 60.0f};
    float open[2], cut[2], own[2];
    const auto draw = [&](float* db) {
        for (std::uint32_t i = 0; i < values.size(); ++i) values[i] = p->param(i);
        p->response()->frequency(ParamSnapshot{values.data(), static_cast<std::uint32_t>(values.size())}, kFs, hz, db, 2,
                                 -1);
    };
    draw(open);
    p->set_param(amp::kCabLowCut, 500.0f);
    draw(cut);
    p->set_param(amp::kCabBox, 1.0f);
    draw(own);
    CHECK(open[0] > -30.0f && cut[1] < open[1] - 20.0f && own[0] < -100.0f);
    return 0;
}

int an_older_state_keeps_the_shape() {
    auto p = make_amp_plugin();
    p->set_param(amp::kCabBox, 3.0f);
    std::string error;
    CHECK(load_state(*p, R"({"processor":"org.sonora.amp","state_version":3,"params":{"voice":5}})", error));
    CHECK(p->param(amp::kCabBox) == 0.0f && p->param(amp::kCabLowCut) == 20.0f &&
          p->param(amp::kCabHighCut) == 20000.0f);
    return 0;
}

}  // namespace

int main() {
    if (appended() || matches_the_cabinet() || hands_over_live() || cuts_move(0) || cuts_move(1) ||
        loads_while_resting(0) || loads_while_resting(3) || no_stale_tail(0, false) || no_stale_tail(3, true) ||
        heads_take_a_response() || curve() || an_older_state_keeps_the_shape())
        return 1;
    std::printf("amp cabinet parity: ok\n");
    return 0;
}
