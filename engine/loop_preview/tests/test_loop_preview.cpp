// SPDX-License-Identifier: GPL-3.0-or-later
//
// loop.preview.start / stop through the registry (ADR-0260, ADR-0275):
// the contract's refusals, the half-percent unity edge, the Varispeed
// switch past 30 s, the cache, the events, and no allocation in the
// callback with a preview playing.
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <memory>
#include <new>
#include <random>
#include <string>
#include <thread>
#include <vector>

#include "sonora/command.h"
#include "sonora/loop_preview/loop_preview_service.h"

namespace {
thread_local bool t_counting = false;
std::atomic<long> g_allocations{0};
void* counted(std::size_t n) {
    if (t_counting) g_allocations.fetch_add(1, std::memory_order_relaxed);
    if (void* p = std::malloc(n > 0 ? n : 1)) return p;
    throw std::bad_alloc();
}
}  // namespace

void* operator new(std::size_t n) { return counted(n); }
void* operator new[](std::size_t n) { return counted(n); }
void operator delete(void* p) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
void operator delete[](void* p, std::size_t) noexcept { std::free(p); }

#define CHECK(cond)                                                      \
    do {                                                                 \
        if (!(cond)) {                                                   \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, \
                         #cond);                                         \
            return 1;                                                    \
        }                                                                \
    } while (0)

namespace api = sonora::api;
namespace lp = sonora::loop_preview;
namespace stretch = sonora::stretch;

namespace {

constexpr std::uint32_t kRate = 8000;  // small files, same rules
constexpr std::uint32_t kBlock = 256;

std::string g_dir;

void put16(std::ofstream& f, std::uint16_t v) { f.put(char(v & 0xff)).put(char(v >> 8)); }
void put32(std::ofstream& f, std::uint32_t v) {
    put16(f, std::uint16_t(v & 0xffff));
    put16(f, std::uint16_t(v >> 16));
}

// A mono 16-bit WAV of `seconds` at `rate`, a slow ramp so a cache hit and a
// miss differ in content.
std::string write_wav(const std::string& name, double seconds, std::uint32_t rate = kRate,
                      int seed = 1) {
    const std::string path = g_dir + "/" + name;
    const auto frames = static_cast<std::uint32_t>(seconds * rate);
    std::ofstream f(path, std::ios::binary);
    f.write("RIFF", 4);
    put32(f, 36 + frames * 2);
    f.write("WAVEfmt ", 8);
    put32(f, 16);
    put16(f, 1);
    put16(f, 1);
    put32(f, rate);
    put32(f, rate * 2);
    put16(f, 2);
    put16(f, 16);
    f.write("data", 4);
    put32(f, frames * 2);
    for (std::uint32_t i = 0; i < frames; ++i) put16(f, std::uint16_t((i * seed) % 8000));
    return path;
}

// Counts the stretches and remembers the algorithm, then resamples linearly.
struct Seen {
    int made = 0;
    stretch::Algorithm algorithm = stretch::Algorithm::Polyphonic;
};
class RecordingStretcher final : public stretch::Stretcher {
public:
    explicit RecordingStretcher(Seen& seen) : seen_(seen) {}
    bool process(const stretch::Planar& in, const stretch::WarpMap& map, stretch::Algorithm a,
                 stretch::Planar& out, std::string& why) override {
        seen_.algorithm = a;
        return stretch::LinearResampleStretcher().process(in, map, a, out, why);
    }

private:
    Seen& seen_;
};

struct Rig {
    sonora::CommandRegistry registry;
    std::unique_ptr<lp::LoopPreviewService> service;
    bool recording = false;
    Seen seen;
    std::vector<api::LoopPreviewEnded> events;

    Rig() {
        lp::LoopPreviewDeps deps;
        deps.sample_rate = kRate;
        deps.recording = [this] { return recording; };
        deps.stretcher = [this](std::uint32_t, const std::atomic<bool>&) {
            ++seen.made;
            return std::unique_ptr<stretch::Stretcher>(new RecordingStretcher(seen));
        };
        deps.announce = [this](const api::EngineEvent& e) {
            api::LoopPreviewEnded ended;
            std::string why;
            if (api::from_event(e, ended, why)) events.push_back(ended);
        };
        ok = lp::install_loop_preview(registry, service, std::move(deps));
    }
    bool ok = false;

    sonora::DispatchResult start(const std::string& path, std::uint32_t ratio, std::string& why,
                                 std::uint32_t gain = api::kLoopPreviewUnityGain) {
        api::LoopPreviewRequest r;
        r.path = path;
        r.ratio_micro = ratio;
        r.gain_milli = gain;
        sonora::CommandContext ctx;
        ctx.argument = api::encode_loop_preview_argument(r);
        return registry.dispatch(api::kCommandStartLoopPreview, ctx, why);
    }
    // The worker's job is an event, not a time: wait for it.
    void settle() {
        while (!service->settled()) std::this_thread::yield();
    }
    void period(bool rec = false) {
        std::vector<float> l(kBlock, 0.0f), r(kBlock, 0.0f);
        service->voice().process(l.data(), r.data(), kBlock, rec);
    }
};

int installs_both_commands() {
    Rig rig;
    CHECK(rig.ok);
    CHECK(rig.registry.implemented(api::kCommandStartLoopPreview));
    CHECK(rig.registry.implemented(api::kCommandStopLoopPreview));
    CHECK(rig.registry.dispatch(api::kCommandStopLoopPreview) == sonora::DispatchResult::Ok);
    return 0;
}

int refused_while_recording() {
    Rig rig;
    const std::string path = write_wav("rec.wav", 1.0);
    rig.recording = true;
    std::string why;
    CHECK(rig.start(path, api::kLoopPreviewUnityRatio, why) == sonora::DispatchResult::Failed);
    CHECK(why == api::loop_preview_recording_refusal());
    return 0;
}

int sixty_one_seconds_refused() {
    Rig rig;
    std::string why;
    const std::string long_path = write_wav("long.wav", 61.0);
    CHECK(rig.start(long_path, api::kLoopPreviewUnityRatio, why) ==
          sonora::DispatchResult::Failed);
    CHECK(why == api::loop_preview_too_long_refusal(61));
    // 30 s at half the tempo is 60 s: it fits; a little slower does not
    const std::string half = write_wav("half.wav", 30.0);
    CHECK(rig.start(half, 490000, why) == sonora::DispatchResult::Failed);
    CHECK(why == api::loop_preview_too_long_refusal(62));
    CHECK(rig.start(half, 500000, why) == sonora::DispatchResult::Ok);
    rig.settle();
    return 0;
}

int undecodable_refused() {
    Rig rig;
    const std::string path = g_dir + "/not_audio.wav";
    std::ofstream(path) << "this is not a wave file";
    std::string why;
    CHECK(rig.start(path, api::kLoopPreviewUnityRatio, why) == sonora::DispatchResult::Failed);
    const std::string prefix = api::loop_preview_undecodable_refusal(path, "");
    CHECK(why.size() > prefix.size() && why.compare(0, prefix.size(), prefix) == 0);
    return 0;
}

int unity_edge_is_half_a_percent() {
    CHECK(!lp::needs_stretch(1005000));
    CHECK(!lp::needs_stretch(995000));
    CHECK(lp::needs_stretch(1005001));
    CHECK(lp::needs_stretch(994999));
    Rig rig;
    const std::string path = write_wav("edge.wav", 1.0);
    std::string why;
    CHECK(rig.start(path, 1005000, why) == sonora::DispatchResult::Ok);
    rig.settle();
    CHECK(rig.seen.made == 0);
    CHECK(rig.start(path, 1005001, why) == sonora::DispatchResult::Ok);
    rig.settle();
    CHECK(rig.seen.made == 1);
    CHECK(rig.seen.algorithm == stretch::Algorithm::Rhythmic);
    return 0;
}

int varispeed_past_thirty_seconds_and_cached() {
    Rig rig;
    const std::string path = write_wav("thirty_one.wav", 31.0, kRate, 3);
    std::string why;
    CHECK(rig.start(path, 1100000, why) == sonora::DispatchResult::Ok);
    rig.settle();
    CHECK(rig.seen.made == 1);
    CHECK(rig.seen.algorithm == stretch::Algorithm::Varispeed);
    CHECK(rig.start(path, 1100000, why) == sonora::DispatchResult::Ok);
    rig.settle();
    CHECK(rig.seen.made == 1);  // the same file at the same ratio: the cache
    CHECK(rig.start(path, 1200000, why) == sonora::DispatchResult::Ok);
    rig.settle();
    CHECK(rig.seen.made == 2);
    return 0;
}

int plays_to_its_end_without_allocating() {
    Rig rig;
    // at another rate, so the resampler runs too
    const std::string path = write_wav("short.wav", 0.25, 16000);
    std::string why;
    CHECK(rig.start(path, api::kLoopPreviewUnityRatio, why, 500) == sonora::DispatchResult::Ok);
    rig.settle();
    std::vector<float> l(kBlock, 0.0f), r(kBlock, 0.0f);
    const long before = g_allocations.load();
    t_counting = true;
    int blocks = 0;
    rig.service->voice().process(l.data(), r.data(), kBlock, false);
    const bool sounding = rig.service->voice().sounding();
    for (blocks = 1; rig.service->voice().sounding() && blocks < 100; ++blocks) {
        rig.service->voice().process(l.data(), r.data(), kBlock, false);
    }
    t_counting = false;
    CHECK(g_allocations.load() == before);
    CHECK(sounding);
    CHECK(blocks == 8);  // 2000 frames at 8 kHz
    rig.service->follow();
    CHECK(rig.events.size() == 1);
    CHECK(rig.events[0].why == api::LoopPreviewEnd::Finished);
    CHECK(rig.events[0].path == path);
    return 0;
}

int ends_are_said_once_each() {
    Rig rig;
    const std::string a = write_wav("a.wav", 2.0, kRate, 5);
    const std::string b = write_wav("b.wav", 2.0, kRate, 7);
    std::string why;
    CHECK(rig.start(a, api::kLoopPreviewUnityRatio, why) == sonora::DispatchResult::Ok);
    rig.settle();
    rig.period();
    CHECK(rig.start(b, api::kLoopPreviewUnityRatio, why) == sonora::DispatchResult::Ok);
    rig.settle();
    rig.period();
    rig.period(true);  // a take starts
    rig.service->follow();
    CHECK(rig.events.size() == 2);
    CHECK(rig.events[0].why == api::LoopPreviewEnd::Replaced && rig.events[0].path == a);
    CHECK(rig.events[1].why == api::LoopPreviewEnd::Recording && rig.events[1].path == b);

    CHECK(rig.start(a, api::kLoopPreviewUnityRatio, why) == sonora::DispatchResult::Ok);
    rig.settle();
    rig.period();
    CHECK(rig.registry.dispatch(api::kCommandStopLoopPreview) == sonora::DispatchResult::Ok);
    rig.period();
    rig.service->follow();
    CHECK(rig.events.size() == 3);
    CHECK(rig.events[2].why == api::LoopPreviewEnd::Stopped);

    // posted, never taken by the audio thread, then the session closes
    CHECK(rig.start(b, api::kLoopPreviewUnityRatio, why) == sonora::DispatchResult::Ok);
    rig.settle();
    rig.service->close();
    rig.period();
    rig.service->follow();
    CHECK(rig.events.size() == 4);
    CHECK(rig.events[3].why == api::LoopPreviewEnd::Closed && rig.events[3].path == b);
    rig.period();
    rig.service->follow();
    CHECK(rig.events.size() == 4);
    return 0;
}

}  // namespace

int main() {
    namespace fs = std::filesystem;
    const fs::path dir = fs::temp_directory_path() /
                         ("loop_preview_" + std::to_string(std::random_device{}()));
    fs::create_directories(dir);
    g_dir = dir.string();
    int failed = 0;
    failed |= installs_both_commands();
    failed |= refused_while_recording();
    failed |= sixty_one_seconds_refused();
    failed |= undecodable_refused();
    failed |= unity_edge_is_half_a_percent();
    failed |= varispeed_past_thirty_seconds_and_cached();
    failed |= plays_to_its_end_without_allocating();
    failed |= ends_are_said_once_each();
    fs::remove_all(dir);
    if (failed) return 1;
    std::puts("loop_preview: ok");
    return 0;
}
