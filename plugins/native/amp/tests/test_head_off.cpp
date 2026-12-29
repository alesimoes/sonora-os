// SPDX-License-Identifier: GPL-3.0-or-later
//
// "head_on" off: the cabinet alone on the input.
// - On is the default, and a state without the key plays as it did.
// - Off is what AS Cab plays with the same choices, for a head, an older voice
//   and the capture, mono and stereo, as late as the amp reports.
// - Off with "cab" off is the input, and "input" still trims it.
// - Thrown while the audio runs it makes no step, allocates nothing, and
//   leaves the amplifier alone behind it.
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

constexpr double kFs = 48000.0;
constexpr std::uint32_t kBlock = 128;
constexpr int kCapture = 0, kCrown = 3, kRazor = 5, kChime = 9;

std::uint32_t index_of(const Processor& p, const char* id) {
    const Descriptor& d = p.descriptor();
    for (std::uint32_t i = 0; i < d.param_count; ++i)
        if (std::strcmp(d.params[i].id, id) == 0) return i;
    std::fprintf(stderr, "no parameter %s\n", id);
    std::abort();
}

void adjust(Processor& p, const Settings& s) {
    for (const auto& [id, v] : s) p.set_param(index_of(p, id), v);
}

std::unique_ptr<Amp> amp_at(int voice, const Settings& s, double fs = kFs, std::uint32_t channels = 2) {
    auto p = make_amp_plugin();
    p->set_budget(amp::Budget{1e12, 1e12});
    p->set_param(amp::kVoice, static_cast<float>(voice));
    adjust(*p, s);
    p->prepare(fs, kBlock, channels);
    return p;
}

// `hook(n)` before each block returns the value to send "head_on", or -1.
template <class Hook>
Chans render(Processor& p, const Chans& x, Hook hook) {
    Chans y(x.size(), std::vector<float>(x[0].size()));
    long inside = 0;
    for (std::size_t at = 0; at < x[0].size(); at += kBlock) {
        const float* in[2] = {x[0].data() + at, x[x.size() - 1].data() + at};
        float* out[2] = {y[0].data() + at, y[y.size() - 1].data() + at};
        const auto n = static_cast<std::uint32_t>(std::min<std::size_t>(kBlock, x[0].size() - at));
        const AudioBuffers io{in, out, nullptr, static_cast<std::uint32_t>(x.size()), 0, n};
        const float v = hook(at / kBlock);
        // Off the block's edge: the switch lands on its sample.
        const ParamEvent e{std::min<std::uint32_t>(37, n - 1), amp::kHeadOn, v};
        const long before = g_allocations.load();
        p.process(io, &e, v >= 0.0f ? 1 : 0, Transport{});
        inside += g_allocations.load() - before;
    }
    if (inside != 0) {
        std::fprintf(stderr, "FAIL process() allocated %ld times\n", inside);
        std::exit(1);
    }
    return y;
}
Chans render(Processor& p, const Chans& x) {
    return render(p, x, [](std::size_t) { return -1.0f; });
}

// Noise under a first-order 3 kHz low-pass, about a distorted guitar's balance.
// The channels differ: a path that sums them is seen.
Chans noise(double fs, double seconds, std::uint32_t channels) {
    Chans x(channels, std::vector<float>(static_cast<std::size_t>(fs * seconds)));
    std::uint32_t r = 99u;
    const double a = std::exp(-6.283185307 * 3000.0 / fs);
    for (auto& c : x) {
        double z = 0.0;
        for (float& v : c) {
            r = r * 1664525u + 1013904223u;
            z = a * z + (1.0 - a) * (static_cast<double>(r >> 8) / 8388608.0 - 1.0);
            v = static_cast<float>(0.8 * z);
        }
    }
    return x;
}

double peak(const Chans& x) {
    double m = 0.0;
    for (const auto& c : x)
        for (float v : c) m = std::max(m, static_cast<double>(std::fabs(v)));
    return m;
}

// max |a[n] - b[n - lag]| over [from, to).
double worst(const Chans& a, const Chans& b, std::size_t lag = 0, std::size_t from = 0, std::size_t to = ~std::size_t{0}) {
    double m = 0.0;
    for (std::size_t c = 0; c < a.size(); ++c)
        for (std::size_t n = std::max(lag, from); n < std::min(to, a[c].size()); ++n)
            m = std::max(m, static_cast<double>(std::fabs(a[c][n] - b[c][n - lag])));
    return m;
}

double rms_db(const Chans& x) {
    double s = 0.0;
    for (const auto& c : x)
        for (float v : c) s += static_cast<double>(v) * v;
    return 10.0 * std::log10(s / static_cast<double>(x.size() * x[0].size()));
}

int appended_and_on() {
    auto p = make_amp_plugin();
    const Descriptor& d = p->descriptor();
    CHECK(d.param_count == amp::kParamCount && amp::kHeadOn == d.param_count - 2 &&
          amp::kCabMicOn == d.param_count - 1);
    CHECK(amp::kHeadOn == amp::kCabDistance + 1 && index_of(*p, "cab_distance") == 45);
    const ParamInfo& h = d.params[amp::kHeadOn];
    CHECK(std::strcmp(h.id, "head_on") == 0 && h.def == 1.0f && !h.reconfigures);
    CHECK(make_amp()->descriptor().param_count == amp::kBaseParamCount);
    p->set_param(amp::kHeadOn, 0.0f);
    std::string error;
    CHECK(load_state(*p, R"({"processor":"org.sonora.amp","state_version":3,"params":{"voice":5}})", error));
    CHECK(p->param(amp::kHeadOn) == 1.0f);
    return 0;
}

int is_as_cab(int voice, double fs, std::uint32_t channels) {
    // Chime's partner is another cabinet and microphone than the rest here;
    // a voice with no partner has Razor's.
    const Settings matched = voice == kChime ? Settings{{"cabinet", 10}, {"speaker", 5}, {"mic", 1}}
                                             : Settings{{"cabinet", 7}, {"speaker", 1}, {"mic", 0}};
    auto off = amp_at(voice, {{"head_on", 0.0f}, {"gain", 9.0f}, {"gate", -20.0f}}, fs, channels);
    auto on = amp_at(voice, {}, fs, channels);
    CHECK(off->latency() == on->latency());
    auto box = make_cab_builtin();
    adjust(*box, matched);
    adjust(*box, {{"position", 1.0f}, {"distance", 2.5f}});
    box->prepare(fs, kBlock, channels);
    CHECK(box->latency() == 0);
    const Chans x = noise(fs, 0.4, channels);
    const Chans y = render(*off, x), want = render(*box, x);
    const double d = worst(y, want, off->latency()) / peak(want), level = rms_db(y) - rms_db(x);
    std::printf("voice %d, %.0f Hz, %u ch: against AS Cab %.2e of peak, level %+.2f dB, latency %u\n", voice, fs,
                channels, d, level, off->latency());
    CHECK(d < 1e-5);
    // The response is 0 dB on average from 100 Hz to 5 kHz; what the box and the
    // microphone take outside that is the cabinet's (most with Chime's ribbon).
    CHECK(std::fabs(level) < 4.0);
    // The panel draws what is heard.
    std::vector<float> values(off->descriptor().param_count);
    for (std::uint32_t i = 0; i < values.size(); ++i) values[i] = off->param(i);
    const float hz = 1000.0f;
    float db = -200.0f;
    off->response()->frequency(ParamSnapshot{values.data(), static_cast<std::uint32_t>(values.size())}, fs, &hz, &db, 1, -1);
    CHECK(db > -30.0f);
    return 0;
}

int passes(int voice) {
    auto p = amp_at(voice, {{"head_on", 0.0f}, {"cab", 0.0f}});
    const Chans x = noise(kFs, 0.2, 2);
    CHECK(worst(render(*p, x), x, p->latency()) == 0.0);
    auto louder = amp_at(voice, {{"head_on", 0.0f}, {"cab", 0.0f}, {"input", 6.0f}});
    const double gain = rms_db(render(*louder, x)) - rms_db(x);
    CHECK(std::fabs(gain - 6.0) < 0.05);
    // The dry path is as late as the bare one.
    auto half = amp_at(voice, {{"head_on", 0.0f}, {"cab", 0.0f}, {"mix", 50.0f}});
    CHECK(worst(render(*half, x), x, half->latency()) < 1e-6);
    return 0;
}

double step(const Chans& y, std::size_t from, std::size_t to) {
    double m = 0.0;
    for (std::size_t n = from + 1; n < to; ++n) m = std::max(m, static_cast<double>(std::fabs(y[0][n] - y[0][n - 1])));
    return m;
}

int thrown(int voice, float cabinet) {
    Chans x(2, std::vector<float>(kBlock * 400));
    for (std::size_t n = 0; n < x[0].size(); ++n)
        x[0][n] = x[1][n] = static_cast<float>(0.25 * std::sin(6.283185307 * 220.0 * static_cast<double>(n) / kFs));
    auto on = amp_at(voice, {{"cab", cabinet}}), off = amp_at(voice, {{"cab", cabinet}, {"head_on", 0.0f}});
    const Chans yon = render(*on, x), yoff = render(*off, x);
    auto p = amp_at(voice, {{"cab", cabinet}});
    const std::size_t out_at = 100, in_at = 200;
    const Chans y = render(*p, x, [&](std::size_t b) { return b == out_at ? 0.0f : b == in_at ? 1.0f : -1.0f; });
    const std::size_t a = out_at * kBlock, b = in_at * kBlock;
    const double steady = std::max(step(yon, a / 2, x[0].size()), step(yoff, a / 2, x[0].size()));
    const double ratio = step(y, a, y[0].size()) / steady;
    const double gone = worst(y, yoff, 0, a + 9600, b) / peak(yoff), back = worst(y, yon, 0, b + 19200) / peak(yon);
    std::printf("voice %d, cab %.0f, thrown: largest step / steady's %.3f, off settles to %.1e, on to %.1e\n", voice,
                cabinet, ratio, gone, back);
    CHECK(worst(y, yon, 0, 0, a) == 0.0);
    CHECK(ratio < 1.1);
    CHECK(gone < 1e-5);
    // The supply's sag and the couplings are slow; the capture is not.
    CHECK(back < (voice == kCapture ? 1e-6 : 2e-2));
    return 0;
}

// Flicked faster than it fades: still no step.
int flicked(int voice) {
    Chans x(2, std::vector<float>(kBlock * 200));
    for (std::size_t n = 0; n < x[0].size(); ++n)
        x[0][n] = x[1][n] = static_cast<float>(0.25 * std::sin(6.283185307 * 220.0 * static_cast<double>(n) / kFs));
    auto on = amp_at(voice, {}), off = amp_at(voice, {{"head_on", 0.0f}}), p = amp_at(voice, {});
    const double steady = std::max(step(render(*on, x), 6400, x[0].size()), step(render(*off, x), 6400, x[0].size()));
    const Chans y = render(*p, x, [](std::size_t b) { return b < 60 || b > 120 ? -1.0f : static_cast<float>(b % 3 == 0); });
    CHECK(step(y, 6400, y[0].size()) / steady < 1.1);
    return 0;
}

// A capture loaded while the head is off is taken over, not left Busy.
int loads_while_off() {
    auto p = amp_at(kCapture, {{"head_on", 0.0f}});
    const Chans x = noise(kFs, 0.1, 2);
    CHECK(p->clear_capture() == Amp::LoadResult::Ok);
    render(*p, x);
    CHECK(p->clear_capture() == Amp::LoadResult::Ok);
    return 0;
}

}  // namespace

int main() {
    if (appended_and_on()) return 1;
    for (int voice : {kCapture, kCrown, kRazor, kChime})
        if (is_as_cab(voice, kFs, 2) || passes(voice) || flicked(voice)) return 1;
    if (is_as_cab(kCapture, 44100.0, 1) || is_as_cab(kRazor, 96000.0, 1)) return 1;
    for (int voice : {kCapture, kCrown, kRazor})
        for (float cabinet : {0.0f, 1.0f})
            if (thrown(voice, cabinet)) return 1;
    if (loads_while_off()) return 1;
    std::printf("amp head off: ok\n");
    return 0;
}
