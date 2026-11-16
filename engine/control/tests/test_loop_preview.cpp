// SPDX-License-Identifier: GPL-3.0-or-later
//
// The loop preview on the control thread (ADR-0260): a file decoded at the
// session's rate, played Varispeed off the loop's tempo and unstretched
// within 0.5% of it; refused while a take records, for a file that does
// not decode and for one too long once stretched, in the contract's words;
// and through the control server the commands come with the capability,
// a stop ends the preview with a LoopPreviewEnded naming the file.
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <string>
#include <thread>
#include <vector>

#include "sonora/api/loop_preview.h"
#include "sonora/engine_control_in_process.h"
#include "sonora/loop_preview_service.h"
#include "sonora/session.h"

namespace {

namespace fs = std::filesystem;
using namespace sonora;

#define CHECK(cond)                                                                    \
    do {                                                                               \
        if (!(cond)) {                                                                 \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);     \
            return 1;                                                                  \
        }                                                                              \
    } while (0)

bool mentions(const std::string& text, const char* what) {
    return text.find(what) != std::string::npos;
}

void put32(std::FILE* f, uint32_t v) {
    const unsigned char b[4] = {static_cast<unsigned char>(v), static_cast<unsigned char>(v >> 8),
                                static_cast<unsigned char>(v >> 16),
                                static_cast<unsigned char>(v >> 24)};
    std::fwrite(b, 1, 4, f);
}
void put16(std::FILE* f, uint16_t v) {
    const unsigned char b[2] = {static_cast<unsigned char>(v), static_cast<unsigned char>(v >> 8)};
    std::fwrite(b, 1, 2, f);
}

// A 32-bit float WAV: channel c of frame i is (c + 1) * 0.25.
bool write_wav(const fs::path& path, uint32_t rate, uint16_t channels, uint32_t frames) {
    std::FILE* f = std::fopen(path.string().c_str(), "wb");
    if (f == nullptr) return false;
    const uint32_t data = frames * channels * 4u;
    std::fwrite("RIFF", 1, 4, f);
    put32(f, 36 + data);
    std::fwrite("WAVEfmt ", 1, 8, f);
    put32(f, 16);
    put16(f, 3);
    put16(f, channels);
    put32(f, rate);
    put32(f, rate * channels * 4u);
    put16(f, static_cast<uint16_t>(channels * 4u));
    put16(f, 32);
    std::fwrite("data", 1, 4, f);
    put32(f, data);
    for (uint32_t i = 0; i < frames; ++i) {
        for (uint16_t c = 0; c < channels; ++c) {
            const float v = 0.25f * static_cast<float>(c + 1);
            std::fwrite(&v, 4, 1, f);
        }
    }
    return std::fclose(f) == 0;
}

std::string argument(const fs::path& path, uint32_t ratio = api::kLoopPreviewUnityRatio) {
    api::LoopPreviewRequest q;
    q.path = path.string();
    q.ratio_micro = ratio;
    return api::encode_loop_preview_argument(q);
}

struct Dir {
    fs::path path;
    explicit Dir(const char* name) : path(fs::temp_directory_path() / name) {
        fs::remove_all(path);
        fs::create_directories(path);
    }
    ~Dir() {
        std::error_code ec;
        fs::remove_all(path, ec);
    }
};

int test_render() {
    Dir dir("sonora_test_loop_preview_render");
    const fs::path stereo = dir.path / "stereo.wav";
    const fs::path mono = dir.path / "mono.wav";
    const fs::path slow = dir.path / "cd.wav";
    CHECK(write_wav(stereo, 48000, 2, 4800));
    CHECK(write_wav(mono, 48000, 1, 4800));
    CHECK(write_wav(slow, 44100, 2, 44100));
    std::vector<float> l(48000 * 2), r(48000 * 2);
    std::size_t frames = 0;
    std::string why;

    CHECK(render_loop_preview(stereo.string(), api::kLoopPreviewUnityRatio, 48000, l.size(),
                              l.data(), r.data(), frames, why));
    CHECK(frames == 4800);
    CHECK(l[100] == 0.25f && r[100] == 0.5f);
    CHECK(render_loop_preview(mono.string(), api::kLoopPreviewUnityRatio, 48000, l.size(),
                              l.data(), r.data(), frames, why));
    CHECK(frames == 4800 && l[100] == 0.25f && r[100] == 0.25f);
    // Within 0.5% of the loop's own tempo: not resampled at all.
    CHECK(render_loop_preview(stereo.string(), 1004000, 48000, l.size(), l.data(), r.data(),
                              frames, why));
    CHECK(frames == 4800 && l[100] == 0.25f);
    // Twice the tempo, Varispeed: half as long, the level kept.
    CHECK(render_loop_preview(stereo.string(), 2000000, 48000, l.size(), l.data(), r.data(),
                              frames, why));
    CHECK(frames >= 2399 && frames <= 2401);
    CHECK(std::fabs(l[1200] - 0.25f) < 1e-3f);
    // Another rate: brought to the session's.
    CHECK(render_loop_preview(slow.string(), api::kLoopPreviewUnityRatio, 48000, l.size(),
                              l.data(), r.data(), frames, why));
    CHECK(frames >= 47999 && frames <= 48001);

    // A second of room: the 2 s it lasts at half the tempo does not fit.
    CHECK(!render_loop_preview(slow.string(), 500000, 48000, 48000, l.data(), r.data(), frames,
                               why));
    CHECK(why == api::loop_preview_too_long_refusal(2));
    CHECK(!render_loop_preview((dir.path / "none.wav").string(), api::kLoopPreviewUnityRatio,
                               48000, l.size(), l.data(), r.data(), frames, why));
    CHECK(mentions(why, "could not be read as audio"));
    return 0;
}

int test_service_refusals() {
    Dir dir("sonora_test_loop_preview_service");
    const fs::path loop = dir.path / "loop.wav";
    CHECK(write_wav(loop, 48000, 2, 480));
    LoopPreviewService service(48000, 1);
    std::string why;
    CHECK(!service.start(argument(loop), true, why));
    CHECK(why == api::loop_preview_recording_refusal());
    CHECK(!service.start("1000\t1000000\trelative.wav", false, why));
    // A refusal gives its slot back: both are still there.
    CHECK(service.start(argument(loop), false, why));
    CHECK(service.start(argument(loop), false, why));
    CHECK(!service.start(argument(loop), false, why));
    CHECK(mentions(why, "still starting"));
    return 0;
}

// Polls until `done`; bounded by polls, not by time.
template <typename Done>
bool until(InProcessEngine& engine, api::Inbox& in, Done done) {
    for (int i = 0; i < 20000; ++i) {
        engine.poll(in);
        if (done()) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    return false;
}

const api::CommandReply* reply(const api::Inbox& in, uint64_t seq) {
    for (const api::CommandReply& r : in.replies) {
        if (r.seq == seq) return &r;
    }
    return nullptr;
}

bool ended(const api::Inbox& in, api::LoopPreviewEnded& out) {
    for (const api::EngineEvent& e : in.events) {
        std::string why;
        if (e.kind == api::EventKind::LoopPreviewEnded && api::from_event(e, out, why)) {
            return true;
        }
    }
    return false;
}

// One callback as the audio thread would make it.
void callback(Session& s) {
    std::vector<float> l(256), r(256);
    float* outs[2] = {l.data(), r.data()};
    const float* ins[2] = {nullptr, nullptr};
    backend::AudioBlock b{};
    b.inputs = ins;
    b.input_count = 2;
    b.outputs = outs;
    b.output_count = 2;
    b.nframes = 256;
    s.process(b);
}

int test_through_the_server() {
    Dir dir("sonora_test_loop_preview_server");
    const fs::path loop = dir.path / "loop.wav";
    const fs::path long_loop = dir.path / "long.wav";
    CHECK(write_wav(loop, 48000, 2, 48000));
    CHECK(write_wav(long_loop, 48000, 2, 3 * 48000));
    SessionConfig cfg;
    cfg.dir = (dir.path / "session").string();
    cfg.track_count = 2;
    Session session(cfg);
    session.create_dirs();
    {
        EngineControlServer::Options opts;
        opts.loop_preview_seconds = 2;
        InProcessEngine engine(session, nullptr, opts);
        std::string error;
        CHECK(engine.connect(error));
        const std::vector<std::string>& caps = engine.hello().capabilities;
        CHECK(std::find(caps.begin(), caps.end(), api::kCapabilityLoopPreview) != caps.end());

        api::Inbox in;
        api::LoopPreviewRequest q;
        q.path = long_loop.string();
        uint64_t seq = engine.send(api::start_loop_preview_request(q));
        CHECK(until(engine, in, [&]() { return reply(in, seq) != nullptr; }));
        CHECK(reply(in, seq)->result == DispatchResult::Failed);
        CHECK(reply(in, seq)->message == api::loop_preview_too_long_refusal(3));

        q.path = loop.string();
        seq = engine.send(api::start_loop_preview_request(q));
        CHECK(until(engine, in, [&]() { return reply(in, seq) != nullptr; }));
        CHECK(reply(in, seq)->result == DispatchResult::Ok);
        callback(session);
        seq = engine.send(api::stop_loop_preview_request());
        CHECK(until(engine, in, [&]() { return reply(in, seq) != nullptr; }));
        CHECK(reply(in, seq)->result == DispatchResult::Ok);
        callback(session);
        api::LoopPreviewEnded e;
        CHECK(until(engine, in, [&]() { return ended(in, e); }));
        CHECK(e.why == api::LoopPreviewEnd::Stopped && e.path == loop.string());
        engine.shutdown();
    }
    {
        // No voice: neither the capability nor the commands.
        InProcessEngine bare(session, nullptr, EngineControlServer::Options{});
        std::string error;
        CHECK(bare.connect(error));
        const std::vector<std::string>& none = bare.hello().capabilities;
        CHECK(std::find(none.begin(), none.end(), api::kCapabilityLoopPreview) == none.end());
        api::Inbox in;
        const uint64_t seq = bare.send(api::stop_loop_preview_request());
        CHECK(until(bare, in, [&]() { return reply(in, seq) != nullptr; }));
        CHECK(reply(in, seq)->result == DispatchResult::NotImplemented);
        bare.shutdown();
    }
    return 0;
}

}  // namespace

int main() {
    int failed = 0;
    failed += test_render();
    failed += test_service_refusals();
    failed += test_through_the_server();
    if (failed == 0) std::printf("loop_preview: ok\n");
    return failed == 0 ? 0 : 1;
}
