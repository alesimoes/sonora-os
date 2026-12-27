// SPDX-License-Identifier: GPL-3.0-or-later
//
// The control API on the real engine (ADR-0007 M4, §7): the conformance
// suite FakeEngine passes, run on InProcessEngine over a real Session fed
// by drivers/fake at real-time pace; FakeEngine's command list held to the
// handlers this build installs; the publisher's pace; a backend failure
// reaching the interface as an event and a health flag; a take that stops
// writing reaching it the same way, from the control thread's check; events
// posted before the interface connects arriving after its Hello.
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <limits>
#include <memory>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include "sonora/api/pitch_tune.h"
#include "sonora/active_folder.h"
#include "sonora/api/bounce_report.h"
#include "sonora/api/conformance.h"
#include "sonora/api/consolidate_argument.h"
#include "sonora/api/fake_engine.h"
#include "sonora/api/plugin_editor.h"
#include "sonora/api/wire.h"
#include "sonora/closed_take.h"
#include "sonora/api/mix_assist.h"
#include "sonora/engine_control_in_process.h"
#include "sonora/fake_backend.h"
#include "sonora/machine_latency.h"
#include "sonora/model/op_codec.h"
#include "sonora/model/operations.h"
#include "sonora/model/replication.h"
#include "sonora/model/session_file.h"
#include "sonora/platform/file.h"
#include "sonora/session.h"
#include "sonora/session_files/session_folder.h"
#include "sonora/state_publisher.h"
#include "sonora/wav_writer.h"

static int failures = 0;
#define CHECK(c)                                                              \
    do {                                                                      \
        if (!(c)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); \
            ++failures;                                                       \
        }                                                                     \
    } while (0)

// The engine's threads, held for the conformance suite's take states
// (ADR-0023 §5): the disk thread blocks in its pass, so a punched-out take
// stays closing; the reader skips its passes, so a Record waits.
namespace sonora {
struct DiskThreadTestAccess {
    static void set_pass_hook(DiskThread& d, DiskThread::PassHook hook, void* context) {
        d.set_pass_hook(hook, context);
    }
};
struct DiskReaderTestAccess {
    static void set_hold_hook(DiskReader& r, DiskReader::HoldHook hook, void* context) {
        r.set_hold_hook(hook, context);
    }
};
}  // namespace sonora

namespace {

namespace fs = std::filesystem;
using namespace sonora;
using Clock = std::chrono::steady_clock;

constexpr int kTracks = 4;

uint64_t steady_ns() {
    return static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(
                                     Clock::now().time_since_epoch())
                                     .count());
}

// A session, a fake interface feeding it at real-time pace, and the engine
// on top, owned together so the suite's engine is the whole thing.
class RealEngine final : public api::EngineControl {
public:
    // With `watch_inputs`, the engine's housekeeping reports the inputs as
    // engine/app's does: InputsMissing when they go and when they come
    // back, the health flag and the per-track flags. It does not reconnect
    // them; the test decides when they come back.
    // With `untitled`, `dir` is entered as engine/app enters the folder it
    // made for a new session (ADR-0018 §3), through an ActiveFolder of the
    // rig's own.
    RealEngine(const fs::path& dir, EngineControlServer::Options opts, bool watch_inputs = false,
               bool untitled = false)
        : dir_(dir), session_(config(dir)), audio_(backend_config()) {
        if (watch_inputs) {
            opts.housekeeping_period_ns = 20'000'000;
            opts.housekeeping = [this](EngineControlServer& server) { watch(server); };
        }
        std::string error;
        if (untitled) {
            std::vector<std::string> notices;
            if (!folder_.enter(session_, dir.string(), ActiveFolder::Kind::Untitled, error,
                               notices)) {
                std::fprintf(stderr, "  rig: %s\n", error.c_str());
            }
            opts.active_folder = &folder_;
        }
        ok_ = session_.create_dirs() &&
              audio_.open({"sonora", kTracks, 2, 48000, ""}, session_, error) &&
              audio_.activate(error) && audio_.connect_inputs_in_order() == kTracks;
        if (!ok_) std::fprintf(stderr, "  rig: %s\n", error.c_str());
        DiskThreadTestAccess::set_pass_hook(
            session_.disk(),
            [](void* c) {
                auto* self = static_cast<RealEngine*>(c);
                while (self->hold_disk_.load()) std::this_thread::sleep_for(std::chrono::milliseconds(1));
            },
            this);
        DiskReaderTestAccess::set_hold_hook(
            session_.reader(), [](void* c) { return static_cast<RealEngine*>(c)->hold_reader_.load(); },
            this);
        session_.disk().start();
        engine_ = std::make_unique<InProcessEngine>(session_, &audio_, std::move(opts));
    }
    ~RealEngine() override {
        // A Stop joins the disk thread: never with it held.
        hold_disk_ = false;
        hold_reader_ = false;
        engine_->shutdown();
        audio_.deactivate();
        session_.stop();
        engine_.reset();
        std::error_code ec;
        fs::remove_all(dir_, ec);
    }

    bool connect(std::string& error) override {
        if (!ok_) {
            error = "the rig did not open";
            return false;
        }
        return engine_->connect(error);
    }
    const api::Hello& hello() const override { return engine_->hello(); }
    uint64_t send(const api::CommandRequest& r) override { return engine_->send(r); }
    uint64_t send(const api::ParameterChange& c) override { return engine_->send(c); }
    uint64_t send(const api::PluginParameterChange& c) override { return engine_->send(c); }
    uint64_t submit(const api::ModelRequest& m) override { return engine_->submit(m); }
    void poll(api::Inbox& in) override { engine_->poll(in); }
    api::StateView& state() override { return engine_->state(); }

    InProcessEngine& engine() { return *engine_; }
    void hold_disk(bool hold) { hold_disk_ = hold; }
    void hold_reader(bool hold) { hold_reader_ = hold; }
    FakeBackend& audio() { return audio_; }
    Session& session() { return session_; }

    // Track 1's next take stops writing after a few frames: the WAV size
    // limit, lowered, stands in for a full disk. Called while stopped.
    void set_takes_fail(bool fail) {
        session_.tracks()[0]->writer().set_rf64_allowed(false);
        session_.tracks()[0]->writer().set_riff_size_limit(fail ? kFailingRiffSize
                                                                : WavWriter::kRiffSizeLimit);
    }
    void set_inputs_present(bool present) {
        if (present) {
            audio_.connect_inputs_in_order();
        } else {
            for (uint32_t i = 0; i < kTracks; ++i) audio_.unpatch(i);
        }
    }
    // The document the engine would start with in `dir`: the rig's
    // tracks, and a session id a test can write into a take beforehand.
    static model::Snapshot start_document(const fs::path& dir) {
        Session probe(config(dir));
        return engine_document(probe);
    }
    // A take as a crash leaves it: written and closed by this engine's
    // writer, with its header, and in no source.
    bool leave_orphan_take(const std::string& name, const std::string& session,
                           const std::string& session_id, int take, uint64_t track_id,
                           uint64_t position, uint64_t frames) {
        WavWriter w;
        w.set_description(take_description(take, track_id, session, nullptr, nullptr, session_id));
        if (!w.open((dir_ / "Audio Files" / name).string(), 48000, 1, WavWriter::Format::Int24,
                    position)) {
            return false;
        }
        const std::vector<float> audio(frames, 0.25f);
        return w.write(audio.data(), audio.size()) && w.close();
    }

private:
    // The header and a few frames.
    static constexpr uint64_t kFailingRiffSize = 700;

    void watch(EngineControlServer& server) {
        const int n = audio_.connected_input_count();
        const std::string missing = n == 0 ? "no capture input is connected" : "";
        if (missing != inputs_said_) {
            api::EngineEvent e;
            e.kind = api::EventKind::InputsMissing;
            e.text = missing;
            server.post_event(e);
            inputs_said_ = missing;
        }
        server.set_inputs_connected(static_cast<uint32_t>(n), true);
        for (uint32_t i = 0; i < kTracks; ++i) {
            server.set_input_connected(i, audio_.input_connected(i));
        }
    }

public:
    static constexpr uint32_t kCableFrames = 300;

private:
    std::string inputs_said_ = "(unset)";   // the control thread's
    static SessionConfig config(const fs::path& dir) {
        SessionConfig cfg;
        cfg.dir = dir.string();
        cfg.track_count = kTracks;
        cfg.ring_seconds = 1.0;
        return cfg;
    }
    static FakeBackend::Config backend_config() {
        FakeBackend::Config cfg;
        FakeBackend::Device d = FakeBackend::umc1820();
        d.capture = kTracks;
        cfg.devices = {d};
        cfg.mode = FakeBackend::Mode::Thread;
        // The latency probe's cable (ADR-0019, update of 2026-10-26): out_2
        // back into the last input.
        cfg.loopbacks = {{1, 0, kTracks - 1, kCableFrames}};
        return cfg;
    }

    fs::path dir_;
    std::atomic<bool> hold_disk_{false};
    std::atomic<bool> hold_reader_{false};
    Session session_;
    FakeBackend audio_;
    ActiveFolder folder_;
    std::unique_ptr<InProcessEngine> engine_;
    bool ok_ = false;
};

fs::path fresh_dir(const char* what) {
    static int n = 0;
    fs::path p = fs::temp_directory_path() /
                 ("sonora_test_control_" + std::string(what) + "_" + std::to_string(++n));
    std::error_code ec;
    fs::remove_all(p, ec);
    return p;
}

class InProcessRig final : public api::conformance::Rig {
public:
    const char* name() const override { return "InProcessEngine"; }
    std::unique_ptr<api::EngineControl> make(uint32_t protocol, uint32_t layout) override {
        EngineControlServer::Options opts;
        opts.protocol_version = protocol;
        opts.state_layout_version = layout;
        return std::make_unique<RealEngine>(fresh_dir("conformance"), opts, true);
    }
    uint64_t now_ns() override { return steady_ns(); }
    void wait_ns(uint64_t ns) override {
        std::this_thread::sleep_for(std::chrono::nanoseconds(ns));
    }
    void kill(api::EngineControl& e) override {
        static_cast<RealEngine&>(e).engine().shutdown();
    }
    bool has_signal() const override { return true; }
    bool set_takes_fail(api::EngineControl& e, bool fail) override {
        static_cast<RealEngine&>(e).set_takes_fail(fail);
        return true;
    }
    bool set_inputs_present(api::EngineControl& e, bool present) override {
        static_cast<RealEngine&>(e).set_inputs_present(present);
        return true;
    }
    bool hold_takes_closing(api::EngineControl& e, bool hold) override {
        static_cast<RealEngine&>(e).hold_disk(hold);
        return true;
    }
    bool hold_record_start(api::EngineControl& e, bool hold) override {
        static_cast<RealEngine&>(e).hold_reader(hold);
        return true;
    }
    bool leave_orphan_take(api::EngineControl& e, const std::string& name,
                           const std::string& session, const std::string& session_id, int take,
                           uint64_t track_id, uint64_t position, uint64_t frames) override {
        return static_cast<RealEngine&>(e).leave_orphan_take(name, session, session_id, take,
                                                             track_id, position, frames);
    }
    bool latency_cable(uint32_t& output, uint32_t& input, uint32_t& frames) const override {
        output = 2;
        input = kTracks;
        frames = RealEngine::kCableFrames;
        return true;
    }
    bool places_closed_takes() const override { return true; }
    int take_files_in(api::EngineControl&, const std::string& folder, int take) override {
        char suffix[16];
        std::snprintf(suffix, sizeof suffix, "_%02d.wav", take);
        const std::string tail = suffix;
        int files = 0;
        std::error_code ec;
        for (fs::directory_iterator it(fs::path(folder) / "Audio Files", ec), end;
             !ec && it != end; it.increment(ec)) {
            const std::string name = it->path().filename().string();
            if (name.size() > tail.size() &&
                name.compare(name.size() - tail.size(), tail.size(), tail) == 0) {
                ++files;
            }
        }
        return files;
    }
};

// Polls until `pred` holds. No wall-clock bound: the engine's own events end
// the wait (a render or a save under load takes as long as the machine
// needs), and a real hang is ctest's timeout, not a guess in milliseconds.
template <typename Pred>
bool until(api::EngineControl& e, api::Inbox& in, Pred pred) {
    for (;;) {
        e.poll(in);
        if (pred()) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
}

// Set by engine/elastic/CMakeLists.txt when Rubber Band is found, so the
// expectation follows the build, not a guess about the host.
#ifdef SONORA_ELASTIC_BUILT
constexpr bool kElasticBuilt = true;
#else
constexpr bool kElasticBuilt = false;
#endif

void same_commands_as_the_fake() {
    RealEngine real(fresh_dir("commands"), {});
    std::string error;
    CHECK(real.connect(error));
    std::vector<std::string> a = real.hello().implemented_commands;
    std::vector<std::string> b = api::testing::FakeEngine::engine_commands();
    // audio.elastic is installed only where Rubber Band was found at build
    // time (engine/elastic/CMakeLists.txt); the fake opts in by capability.
    if (kElasticBuilt) b.push_back("audio.elastic");
    // The fake announces the stereo pair of commands only with
    // track.stereo_combine in its capabilities (ADR-0279).
    b.push_back(api::kCommandCombineStereo);
    b.push_back(api::kCommandSplitMono);
    // And the Mix Assistant's three only with mix.assist (ADR-0307).
    b.push_back(api::kCommandProposeMixPlan);
    b.push_back(api::kCommandMixFeatures);
    b.push_back(api::kCommandApplyMixPlan);
    // mix.refx.register rides with them (ADR-0349).
    b.push_back(api::kCommandRegisterRefStyle);
    // And about.get only with about (ADR-0343), on by default in both.
    b.push_back(api::kCommandAboutGet);
    // And Remove Unused Audio's six only with session.unused_media (ADR-0358).
    for (const char* id : {api::kCommandScanUnusedMedia, api::kCommandUnusedMediaPage,
                           api::kCommandRemoveUnusedMedia, api::kCommandListSessionTrash,
                           api::kCommandRestoreTrash, api::kCommandPurgeTrash}) {
        b.push_back(id);
    }
    std::sort(a.begin(), a.end());
    std::sort(b.begin(), b.end());
    if (a != b) {
        std::fprintf(stderr,
                     "FAIL FakeEngine::engine_commands() is not what engine/control installs;"
                     " update the fake in the same change as the handlers\n");
        ++failures;
    }
    // An interface sends its selection as play's range only to an engine
    // announcing it (ADR-0007 §6); the fake announces what the engine does.
    std::vector<std::string> real_caps = {api::kCapabilityPlayRange, api::kCapabilityBounce,
                                          api::kCapabilityBounceRange, api::kCapabilityRender, api::kCapabilityRenderInsert,
                                          api::kCapabilityStems, api::kCapabilityPluginEditor,
                                          api::kCapabilityPluginGraphs, api::kCapabilityBounceSource,
                                          api::kCapabilityBouncePreFader, api::kCapabilityBounceBeforeInsert,
                                          api::kCapabilityAbout,
                                          api::kCapabilityUnusedMedia,
                                          api::kCapabilityBounceDropouts,
                                          api::kCapabilityStereoCombine,
                                          api::kCapabilityConsolidateBatch,
                                          api::kCapabilityPitchTune, api::kCapabilityPitchTime};
    if (kElasticBuilt) real_caps.push_back(api::kCapabilityElastic);
    real_caps.push_back(api::kCapabilityMixAssist);
    CHECK(real.hello().capabilities == real_caps);
    // The fake's default still stands for an engine before ADR-0087, the
    // one the interface's tests of the hidden entry rely on; it opts in by
    // adding track.render.insert, as --fake-engine does.
    std::vector<std::string> fake_caps = api::testing::FakeEngine::Config{}.capabilities;
    fake_caps.insert(std::find(fake_caps.begin(), fake_caps.end(), api::kCapabilityStems),
                     api::kCapabilityRenderInsert);
    // ADR-0302: the fake opts in to the bounce range as --fake-engine would.
    fake_caps.insert(std::find(fake_caps.begin(), fake_caps.end(), api::kCapabilityRender),
                     api::kCapabilityBounceRange);
    // And to the bounce before an insert.
    fake_caps.insert(std::find(fake_caps.begin(), fake_caps.end(), api::kCapabilityAbout),
                     api::kCapabilityBounceBeforeInsert);
    // ADR-0358: the fake opts in to unused media as the engine does.
    fake_caps.insert(std::find(fake_caps.begin(), fake_caps.end(), api::kCapabilityAbout) + 1,
                     api::kCapabilityUnusedMedia);
    // ADR-0306: the fake opts in to the dropout report as the engine does.
    fake_caps.push_back(api::kCapabilityBounceDropouts);
    fake_caps.push_back(api::kCapabilityStereoCombine);
    fake_caps.push_back(api::kCapabilityConsolidateBatch);
    // ADR-0360: the fake opts in to the tune verb as the engine does.
    fake_caps.push_back(api::kCapabilityPitchTune);
    fake_caps.push_back(api::kCapabilityPitchTime);
    if (kElasticBuilt) fake_caps.push_back(api::kCapabilityElastic);
    fake_caps.push_back(api::kCapabilityMixAssist);
    CHECK(real.hello().capabilities == fake_caps);
    // app.quit is installed by install_session_commands but belongs to the
    // interface (ADR-0007 §5): never announced, and refused if sent.
    CHECK(std::find(a.begin(), a.end(), "app.quit") == a.end());
    api::CommandRequest r;
    r.command = "app.quit";
    const uint64_t seq = real.send(r);
    api::Inbox in;
    CHECK(until(real, in, [&]() { return !in.replies.empty(); }));
    CHECK(!in.replies.empty() && in.replies[0].seq == seq &&
          in.replies[0].result == DispatchResult::NotImplemented);
}

// Paced, never a loop: at a 1 ms period for 200 ms, about 200 publishes;
// never thousands, which is what starved a reader in the measurement.
void publisher_is_paced() {
    const fs::path dir = fresh_dir("pace");
    SessionConfig cfg;
    cfg.dir = dir.string();
    cfg.track_count = 2;
    cfg.ring_seconds = 0.1;
    Session s(cfg);
    api::StateBlockMemory mem(2);
    api::StateWriter w;
    CHECK(w.init(mem.data(), mem.bytes(), 2, 2, 1'000'000));
    StatePublisher p(s, nullptr, w, 1'000'000);
    const auto t0 = Clock::now();
    p.start();
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    p.stop();
    const double ms = std::chrono::duration<double, std::milli>(Clock::now() - t0).count();
    const uint64_t n = p.publishes();
    std::printf("  publisher at 1 ms: %llu publishes in %.0f ms\n",
                static_cast<unsigned long long>(n), ms);
    CHECK(n >= 20);                                  // it runs
    CHECK(n <= static_cast<uint64_t>(ms) + 2);       // and never faster than its period
    // Stopped means stopped: the heartbeat stands still.
    api::StateView v;
    std::string error;
    CHECK(v.attach(mem.data(), mem.bytes(), error));
    const uint64_t hb = v.transport().heartbeat;
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
    CHECK(v.transport().heartbeat == hb);
    std::error_code ec;
    fs::remove_all(dir, ec);
}

// The publisher reads what the audio thread writes and nothing else: an
// armed track and a gain set on the Track show in the block.
void publisher_reads_the_session() {
    const fs::path dir = fresh_dir("reads");
    SessionConfig cfg;
    cfg.dir = dir.string();
    cfg.track_count = 2;
    cfg.ring_seconds = 0.1;
    Session s(cfg);
    api::StateBlockMemory mem(2);
    api::StateWriter w;
    CHECK(w.init(mem.data(), mem.bytes(), 2, 2, 10'000'000));
    StatePublisher p(s, nullptr, w, 10'000'000);
    s.tracks()[1]->set_rec_armed(true);
    s.tracks()[0]->set_gain(0.25f);
    s.tracks()[0]->report_peak(0.5f);
    s.transport().set_playhead(4800);
    p.set_take(7);
    p.set_input_connected(1, true);
    // ADR-0012 §7.3, as the server hands over the playing plan's report.
    p.set_compensation(2048, 1048);
    p.set_track_latency(0, 2048);
    p.set_track_shortfall(1, 1048);
    p.publish_once();
    api::StateView v;
    std::string error;
    CHECK(v.attach(mem.data(), mem.bytes(), error));
    p.publish_once();
    CHECK(v.transport().take == 7);
    CHECK(v.transport().playhead == 4800);
    CHECK(!v.track(0).armed() && v.track(1).armed());
    CHECK(v.track(0).gain == 0.25f);
    CHECK(!v.track(0).input_connected() && v.track(1).input_connected());
    CHECK(v.transport().compensation_frames == 2048);
    CHECK(v.transport().compensation_shortfall_frames == 1048);
    CHECK(v.track(0).latency_frames == 2048 && v.track(1).latency_frames == 0);
    CHECK(!v.track(0).compensation_short() && v.track(1).compensation_short());
    // The first publish took the 0.5 from the Track before this reader
    // attached; the publisher is the one caller of take_peak().
    CHECK(v.take_peak(0) == 0.0f);
    s.tracks()[0]->report_peak(0.75f);
    p.publish_once();
    CHECK(v.take_peak(0) == 0.75f);
    std::error_code ec;
    fs::remove_all(dir, ec);
}

void fatal_backend_reaches_the_interface() {
    RealEngine real(fresh_dir("fatal"), {});
    std::string error;
    CHECK(real.connect(error));
    api::Inbox in;
    real.audio().inject_server_loss();
    const auto fatal = [&]() {
        for (const auto& e : in.events) {
            if (e.kind == api::EventKind::Fatal) return true;
        }
        return false;
    };
    CHECK(until(real, in, fatal));
    for (const auto& e : in.events) {
        if (e.kind == api::EventKind::Fatal) CHECK(!e.text.empty());
    }
    CHECK(until(real, in, [&]() {
        return (real.state().transport().health_flags & api::kHealthServerGone) != 0;
    }));
}

// The take-failure check moved from the terminal loop into the server's
// control thread (EngineControlServer::tick). A writer that fails mid-take
// reaches the interface with the file and the writer's reason, once, and
// the health flag holds until a take records cleanly.
void take_failure_reaches_the_interface() {
    RealEngine real(fresh_dir("take_failed"), {});
    std::string error;
    CHECK(real.connect(error));
    real.set_takes_fail(true);
    api::Inbox in;
    const auto replied = [&](uint64_t seq, DispatchResult want) {
        return until(real, in, [&]() {
            for (const auto& r : in.replies) {
                if (r.seq == seq) return r.result == want;
            }
            return false;
        });
    };
    const auto failures_said = [&]() {
        std::vector<api::EngineEvent> out;
        for (const auto& e : in.events) {
            if (e.kind == api::EventKind::TakeFailed) out.push_back(e);
        }
        return out;
    };
    api::CommandRequest arm;
    arm.command = "track.toggle_arm";
    arm.target = 0;
    CHECK(replied(real.send(arm), DispatchResult::Ok));
    api::CommandRequest rec;
    rec.command = "transport.record";
    CHECK(replied(real.send(rec), DispatchResult::Ok));
    CHECK(until(real, in, [&]() { return !failures_said().empty(); }));
    std::this_thread::sleep_for(std::chrono::milliseconds(200));   // four checks more
    real.poll(in);
    const auto said = failures_said();
    CHECK(said.size() == 1);
    if (!said.empty()) {
        CHECK(said[0].text.find("Audio 1_01.wav") != std::string::npos);
        CHECK(said[0].text.find("4 GB WAV limit") != std::string::npos);
        CHECK(said[0].frame == 1);
    }
    CHECK(until(real, in, [&]() {
        return (real.state().transport().health_flags & api::kHealthTakeFailed) != 0;
    }));
    api::CommandRequest stop;
    stop.command = "transport.stop";
    CHECK(replied(real.send(stop), DispatchResult::Failed));

    real.set_takes_fail(false);
    CHECK(replied(real.send(rec), DispatchResult::Ok));
    CHECK(until(real, in, [&]() {
        return failures_said().size() == 2 &&
               (real.state().transport().health_flags & api::kHealthTakeFailed) == 0;
    }));
    const auto all = failures_said();
    CHECK(all.size() == 2 && all[1].text.empty() && all[1].frame == 2);
    CHECK(replied(real.send(stop), DispatchResult::Ok));
}

// A take left on disk is offered to the first interface to attach, from
// the start (session-format.md, "Crash recovery"). The take being written,
// its header already checkpointed with audio, is in no source yet and must
// never be offered: a session open during it is refused, and once it
// closes it goes in.
void recovery_offer_at_start_and_after_a_take() {
    const fs::path dir = fresh_dir("orphans");
    fs::create_directories(dir / "Audio Files");
    EngineControlServer::Options opts;
    const model::Snapshot start = RealEngine::start_document(dir);
    opts.initial_document = std::make_shared<model::Snapshot>(start);
    {
        WavWriter w;
        w.set_description(
            take_description(5, 0, "Untitled", nullptr, nullptr, start.settings.session_id));
        CHECK(w.open((dir / "Audio Files" / "Audio 3_05.wav").string(), 48000, 1,
                     WavWriter::Format::Int24, 0));
        const std::vector<float> audio(4800, 0.25f);
        CHECK(w.write(audio.data(), audio.size()) && w.close());
    }
    RealEngine real(dir, opts);
    std::string error;
    CHECK(real.connect(error));
    api::Inbox in;
    const auto replied = [&](uint64_t seq, DispatchResult want) {
        return until(real, in, [&]() {
            for (const auto& r : in.replies) {
                if (r.seq == seq) return r.result == want;
            }
            return false;
        });
    };
    const auto offers = [&]() {
        std::vector<std::string> out;
        for (const auto& e : in.events) {
            if (e.kind == api::EventKind::RecoveryOffer) out.push_back(e.text);
        }
        return out;
    };
    CHECK(until(real, in, [&]() { return !offers().empty(); }));
    CHECK(offers().size() == 1 &&
          offers()[0].find("Audio 3_05.wav: take 5, 0.100 s, into the audio pool only") !=
              std::string::npos);

    api::CommandRequest arm;
    arm.command = "track.toggle_arm";
    arm.target = 0;
    CHECK(replied(real.send(arm), DispatchResult::Ok));
    api::CommandRequest rec;
    rec.command = "transport.record";
    CHECK(replied(real.send(rec), DispatchResult::Ok));
    // Past the first checkpoint (SessionConfig::sync_seconds), so the open
    // take's header counts audio.
    std::this_thread::sleep_for(std::chrono::milliseconds(2500));
    api::ModelRequest load;
    load.action = api::ModelAction::Load;
    CHECK(model::serialize(start, model::WriteInfo{"test", 1}, load.op, error));
    load.op = api::wire::encode_load("", load.op);
    // No session opens during a take (ADR-0018 §2), so the take being
    // written is never another session's orphan; the offer stands as it was.
    CHECK(replied(real.submit(load), DispatchResult::Failed));
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    real.poll(in);
    CHECK(offers().size() == 1);

    const std::size_t updates = in.model.size();
    api::CommandRequest stop;
    stop.command = "transport.stop";
    CHECK(replied(real.send(stop), DispatchResult::Ok));
    // Placed, its RecordTake sent, and not offered.
    CHECK(until(real, in, [&]() { return in.model.size() > updates; }));
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    real.poll(in);
    CHECK(offers().size() == 1);
}

// PR #132 review 2: a take punched out on the fly is not placed at the
// punch-out. Its files stay open until the disk thread hears of it, while
// recording_take() is already 0, and its header, checkpointed with audio,
// names no source yet. No session opens during the take (ADR-0018 §2), nor
// while it closes (Session::folder_change_refusal()), so it is never
// offered.
void a_take_just_punched_out_is_never_offered() {
    const fs::path dir = fresh_dir("orphans_punch");
    EngineControlServer::Options opts;
    const model::Snapshot start = RealEngine::start_document(dir);
    opts.initial_document = std::make_shared<model::Snapshot>(start);
    RealEngine real(dir, opts);
    std::string error;
    CHECK(real.connect(error));
    api::Inbox in;
    const auto replied = [&](uint64_t seq, DispatchResult want) {
        return until(real, in, [&]() {
            for (const auto& r : in.replies) {
                if (r.seq == seq) return r.result == want;
            }
            return false;
        });
    };
    const auto offered = [&]() {
        for (const auto& e : in.events) {
            if (e.kind == api::EventKind::RecoveryOffer && !e.text.empty()) return true;
        }
        return false;
    };
    api::CommandRequest arm;
    arm.command = "track.toggle_arm";
    arm.target = 0;
    CHECK(replied(real.send(arm), DispatchResult::Ok));
    api::CommandRequest rec;
    rec.command = "transport.record";
    CHECK(replied(real.send(rec), DispatchResult::Ok));
    api::ModelRequest load;
    load.action = api::ModelAction::Load;
    CHECK(model::serialize(start, model::WriteInfo{"test", 1}, load.op, error));
    load.op = api::wire::encode_load("", load.op);
    CHECK(replied(real.submit(load), DispatchResult::Failed));
    // Past the first checkpoint (SessionConfig::sync_seconds), so the
    // take's header counts audio.
    std::this_thread::sleep_for(std::chrono::milliseconds(2500));
    real.poll(in);
    const std::size_t updates = in.model.size();
    api::CommandRequest punch;
    punch.command = "transport.punch";
    CHECK(replied(real.send(punch), DispatchResult::Ok));
    // Placed: its RecordTake arrives.
    CHECK(until(real, in, [&]() { return in.model.size() > updates; }));
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    real.poll(in);
    CHECK(!offered());
    api::CommandRequest stop;
    stop.command = "transport.stop";
    CHECK(replied(real.send(stop), DispatchResult::Ok));
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    real.poll(in);
    CHECK(!offered());
}

// ADR-0015 §6 on the real engine: a Save while a take is open is said to
// wait, and is answered only after the disk thread's next checkpoint; with
// the transport stopped it is answered at once.
void a_save_during_a_take_follows_a_checkpoint() {
    const fs::path dir = fresh_dir("save_take");
    RealEngine real(dir, {});
    std::string error;
    CHECK(real.connect(error));
    api::Inbox in;
    const auto answer = [&](uint64_t seq, std::chrono::seconds within) -> const api::CommandReply* {
        const auto end = Clock::now() + within;
        while (Clock::now() < end) {
            real.poll(in);
            for (const auto& r : in.replies) {
                if (r.seq == seq) return &r;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        return nullptr;
    };
    model::SessionSettings settings;
    settings.name = "Saved";
    std::string bytes;
    CHECK(model::serialize(model::new_session(settings), model::WriteInfo{"test", 1}, bytes, error));
    const fs::path file = dir / "Saved" / "Saved.sonora";
    api::ModelRequest save;
    save.action = api::ModelAction::Save;
    save.op = api::wire::encode_save(file.string(), bytes);

    api::CommandRequest arm;
    arm.command = "track.toggle_arm";
    arm.target = 0;
    const api::CommandReply* r = answer(real.send(arm), std::chrono::seconds(2));
    CHECK(r != nullptr && r->result == DispatchResult::Ok);
    api::CommandRequest rec;
    rec.command = "transport.record";
    r = answer(real.send(rec), std::chrono::seconds(2));
    CHECK(r != nullptr && r->result == DispatchResult::Ok);

    const uint32_t before = real.session().disk().checkpoints();
    r = answer(real.submit(save), std::chrono::seconds(6));   // sync_seconds is 2
    CHECK(r != nullptr && r->result == DispatchResult::Ok);
    CHECK(real.session().disk().checkpoints() > before);
    CHECK(fs::exists(file));
    const bool said = std::any_of(in.events.begin(), in.events.end(), [](const api::EngineEvent& e) {
        return e.kind == api::EventKind::Notice && e.text == "Saving after the next checkpoint";
    });
    CHECK(said);

    api::CommandRequest stop;
    stop.command = "transport.stop";
    r = answer(real.send(stop), std::chrono::seconds(2));
    CHECK(r != nullptr && r->result == DispatchResult::Ok);
    in.events.clear();
    const auto asked = Clock::now();
    r = answer(real.submit(save), std::chrono::seconds(2));
    CHECK(r != nullptr && r->result == DispatchResult::Ok);
    CHECK(Clock::now() - asked < std::chrono::seconds(1));
    CHECK(std::none_of(in.events.begin(), in.events.end(), [](const api::EngineEvent& e) {
        return e.text == "Saving after the next checkpoint";
    }));
}

}  // namespace
bool wait_for(const std::function<bool()>& pred);
namespace {

// session-format.md, "Saving" step 5 and "Autosave", on the real engine:
// nothing is autosaved while the session has no file; once a Save names
// one, an edit is autosaved within the period beside the backups, one
// generation past the file, the file itself untouched, and not again while
// nothing changes; a second Save keeps the file it replaced as a rotated
// backup.
void the_engine_autosaves_a_session_with_a_file() {
    const fs::path dir = fresh_dir("autosave");
    EngineControlServer::Options opts;
    opts.autosave_period_ms = 50;
    const model::Snapshot start = RealEngine::start_document(dir);
    opts.initial_document = std::make_shared<model::Snapshot>(start);
    RealEngine real(dir, opts);
    std::string error;
    CHECK(real.connect(error));
    api::Inbox in;
    const auto answer = [&](uint64_t seq) -> const api::CommandReply* {
        const auto end = Clock::now() + std::chrono::seconds(4);
        while (Clock::now() < end) {
            real.poll(in);
            for (const auto& r : in.replies) {
                if (r.seq == seq) return &r;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        return nullptr;
    };
    model::SessionSettings settings = start.settings;
    const auto rename = [&](const std::string& name) {
        settings.name = name;
        api::ModelRequest m;
        m.action = api::ModelAction::Apply;
        std::string e;
        model::encode_operation(model::SetSettings{settings}, m.op, e);
        const api::CommandReply* r = answer(real.submit(m));
        return r != nullptr && r->result == DispatchResult::Ok;
    };
    const fs::path file = fs::absolute(dir) / "Song.sonora";
    const fs::path autosave = session_files::autosave_file_of(file.string());
    const auto save = [&](std::uint64_t generation) {
        model::Snapshot s = start;
        s.settings = settings;
        std::string bytes, e;
        if (!model::serialize(s, model::WriteInfo{"test", generation}, bytes, e)) return std::string();
        api::ModelRequest m;
        m.action = api::ModelAction::Save;
        m.op = api::wire::encode_save(file.string(), bytes);
        const api::CommandReply* r = answer(real.submit(m));
        return r != nullptr && r->result == DispatchResult::Ok ? bytes : std::string();
    };

    CHECK(rename("Unsaved"));
    std::this_thread::sleep_for(std::chrono::milliseconds(300));
    CHECK(real.engine().server().autosaves() == 0);
    CHECK(!fs::exists(autosave));

    const std::string first = save(1);
    CHECK(!first.empty());
    CHECK(rename("Edited"));
    CHECK(wait_for([&]() { return real.engine().server().autosaves() == 1 && fs::exists(autosave); }));
    std::string written;
    {
        std::ifstream f(autosave, std::ios::binary);
        std::stringstream s;
        s << f.rdbuf();
        written = s.str();
    }
    std::uint64_t generation = 0;
    CHECK(model::file_save_generation(written, generation) && generation == 2);
    CHECK(written.find("\"Edited\"") != std::string::npos);
    {
        std::ifstream f(file, std::ios::binary);
        std::stringstream s;
        s << f.rdbuf();
        CHECK(s.str() == first);
    }
    // Nothing changed: no second autosave.
    std::this_thread::sleep_for(std::chrono::milliseconds(300));
    CHECK(real.engine().server().autosaves() == 1);

    // A second save keeps what it replaced.
    CHECK(!save(2).empty());
    bool rotated = false;
    std::error_code ec;
    for (fs::directory_iterator it(autosave.parent_path(), ec), end; !ec && it != end; it.increment(ec)) {
        rotated = rotated || session_files::rotated_backup_name(it->path().filename().string(), "Song");
    }
    CHECK(rotated);
}

// #164 review B1 on the real engine: a session reopened after a crash, its
// autosave newer than the file, then edited. The first autosave keeps the
// crash's autosave under another name and says so in a held Notice.
void a_reopened_session_keeps_the_crash_autosave() {
    const fs::path dir = fresh_dir("autosave_reopen");
    EngineControlServer::Options opts;
    opts.autosave_period_ms = 50;
    const model::Snapshot start = RealEngine::start_document(dir);
    opts.initial_document = std::make_shared<model::Snapshot>(start);
    RealEngine real(dir, opts);
    std::string error;
    CHECK(real.connect(error));
    api::Inbox in;
    const auto answer = [&](uint64_t seq) -> const api::CommandReply* {
        const auto end = Clock::now() + std::chrono::seconds(4);
        while (Clock::now() < end) {
            real.poll(in);
            for (const auto& r : in.replies) {
                if (r.seq == seq) return &r;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        return nullptr;
    };
    const fs::path other = fresh_dir("autosave_reopen_song");
    const fs::path file = other / "Song.sonora";
    const fs::path autosave = session_files::autosave_file_of(file.string());
    const auto write = [](const fs::path& p, const std::string& bytes) {
        std::error_code ec;
        fs::create_directories(p.parent_path(), ec);
        std::ofstream out(p, std::ios::binary);
        out << bytes;
        return static_cast<bool>(out);
    };
    std::string bytes, crash;
    CHECK(model::serialize(start, model::WriteInfo{"test", 4}, bytes, error));
    model::Snapshot edited = start;
    edited.settings.name = "Crash edits";
    CHECK(model::serialize(edited, model::WriteInfo{"sonora-engine", 5}, crash, error));
    CHECK(write(file, bytes) && write(autosave, crash));

    api::ModelRequest load;
    load.action = api::ModelAction::Load;
    load.op = api::wire::encode_load(file.string(), bytes);
    const api::CommandReply* r = answer(real.submit(load));
    CHECK(r != nullptr && r->result == DispatchResult::Ok);
    model::SessionSettings settings = start.settings;
    settings.name = "One fader later";
    api::ModelRequest m;
    m.action = api::ModelAction::Apply;
    model::encode_operation(model::SetSettings{settings}, m.op, error);
    r = answer(real.submit(m));
    CHECK(r != nullptr && r->result == DispatchResult::Ok);
    CHECK(wait_for([&]() { return real.engine().server().autosaves() == 1; }));

    bool kept = false;
    std::error_code ec;
    for (fs::directory_iterator it(autosave.parent_path(), ec), end; !ec && it != end; it.increment(ec)) {
        if (it->path() == autosave) continue;
        std::ifstream f(it->path(), std::ios::binary);
        std::stringstream s;
        s << f.rdbuf();
        kept = kept || s.str() == crash;
    }
    CHECK(kept);
    CHECK(wait_for([&]() {
        real.poll(in);
        return std::any_of(in.events.begin(), in.events.end(), [](const api::EngineEvent& e) {
            return e.kind == api::EventKind::Notice && e.text.find("recovered") != std::string::npos;
        });
    }));
    std::error_code rm;
    fs::remove_all(other, rm);
}

// Save As on the real engine, beyond the conformance check: the new folder
// is the active one, a later Save goes there, and the autosave follows it.
void save_as_moves_the_autosave_with_the_session() {
    const fs::path dir = fresh_dir("save_as");
    const fs::path to = fresh_dir("save_as_to") / "Moved";
    EngineControlServer::Options opts;
    opts.autosave_period_ms = 50;
    const model::Snapshot start = RealEngine::start_document(dir);
    opts.initial_document = std::make_shared<model::Snapshot>(start);
    RealEngine real(dir, opts);
    std::string error;
    CHECK(real.connect(error));
    api::Inbox in;
    const auto answer = [&](uint64_t seq) -> const api::CommandReply* {
        const auto end = Clock::now() + std::chrono::seconds(4);
        while (Clock::now() < end) {
            real.poll(in);
            for (const auto& r : in.replies) {
                if (r.seq == seq) return &r;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        return nullptr;
    };
    std::string bytes;
    CHECK(model::serialize(start, model::WriteInfo{"test", 1}, bytes, error));
    const fs::path file = to / "Moved.sonora";
    api::ModelRequest as;
    as.action = api::ModelAction::SaveAs;
    as.op = api::wire::encode_save_as(file.string(), 0, bytes);
    const api::CommandReply* r = answer(real.submit(as));
    CHECK(r != nullptr && r->result == DispatchResult::Ok);
    CHECK(*real.session().folder() == to.lexically_normal().string());
    CHECK(fs::exists(file));
    model::SessionSettings settings = start.settings;
    settings.name = "Moved on";
    api::ModelRequest m;
    m.action = api::ModelAction::Apply;
    model::encode_operation(model::SetSettings{settings}, m.op, error);
    r = answer(real.submit(m));
    CHECK(r != nullptr && r->result == DispatchResult::Ok);
    CHECK(wait_for([&]() { return fs::exists(session_files::autosave_file_of(file.string())); }));
    CHECK(!fs::exists(dir / "Session File Backups"));
}

// #164 review: an autosave that failed is tried again a period later, with
// no further edit; it did not cover the revision it tried.
void a_failed_autosave_is_tried_again() {
    const fs::path dir = fresh_dir("autosave_retry");
    EngineControlServer::Options opts;
    opts.autosave_period_ms = 50;
    const model::Snapshot start = RealEngine::start_document(dir);
    opts.initial_document = std::make_shared<model::Snapshot>(start);
    RealEngine real(dir, opts);
    std::string error;
    CHECK(real.connect(error));
    api::Inbox in;
    const auto answer = [&](uint64_t seq) -> const api::CommandReply* {
        const auto end = Clock::now() + std::chrono::seconds(4);
        while (Clock::now() < end) {
            real.poll(in);
            for (const auto& r : in.replies) {
                if (r.seq == seq) return &r;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        return nullptr;
    };
    const fs::path file = fs::absolute(dir) / "Song.sonora";
    std::string bytes;
    CHECK(model::serialize(start, model::WriteInfo{"test", 1}, bytes, error));
    api::ModelRequest save;
    save.action = api::ModelAction::Save;
    save.op = api::wire::encode_save(file.string(), bytes);
    const api::CommandReply* r = answer(real.submit(save));
    CHECK(r != nullptr && r->result == DispatchResult::Ok);
    // A file where the backups folder goes: the autosave is refused.
    const fs::path blocker = fs::absolute(dir) / "Session File Backups";
    { std::ofstream(blocker) << "not a folder"; }
    model::SessionSettings settings = start.settings;
    settings.name = "Edited";
    api::ModelRequest m;
    m.action = api::ModelAction::Apply;
    model::encode_operation(model::SetSettings{settings}, m.op, error);
    r = answer(real.submit(m));
    CHECK(r != nullptr && r->result == DispatchResult::Ok);
    CHECK(until(real, in, [&]() {
        return std::any_of(in.events.begin(), in.events.end(), [](const api::EngineEvent& e) {
            return e.kind == api::EventKind::Notice && e.text.find("Autosave failed") != std::string::npos;
        });
    }));
    CHECK(real.engine().server().autosaves() == 0);
    std::error_code ec;
    fs::remove(blocker, ec);
    CHECK(wait_for([&]() { return real.engine().server().autosaves() == 1; }));
    CHECK(fs::exists(session_files::autosave_file_of(file.string())));
}

std::atomic<bool> g_hold_saver{false};
std::atomic<int> g_saver_held{0};
// The saver thread, as one copying a large take across volumes, stops at
// its first directory sync while held.
bool holding_sync(const std::string&) {
    if (g_hold_saver.load()) {
        g_saver_held.fetch_add(1);
        while (g_hold_saver.load()) std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    return true;
}

// #164 review: no take starts while a Save As copies; the copy is not
// paced by checkpoints, and the take would land in the folder being left.
// Once the Save As has finished, Record starts one in the new folder.
void no_take_while_a_save_as_copies() {
    const fs::path dir = fresh_dir("save_as_hold");
    const fs::path to = fresh_dir("save_as_hold_to") / "Held";
    EngineControlServer::Options opts;
    opts.save_sync_directory = holding_sync;
    const model::Snapshot start = RealEngine::start_document(dir);
    opts.initial_document = std::make_shared<model::Snapshot>(start);
    RealEngine real(dir, opts);
    struct Release {
        ~Release() { g_hold_saver = false; }
    } release;
    std::string error;
    CHECK(real.connect(error));
    api::Inbox in;
    const auto reply_to = [&](uint64_t seq, api::CommandReply& out) {
        return until(real, in, [&]() {
            for (const auto& r : in.replies) {
                if (r.seq == seq) {
                    out = r;
                    return true;
                }
            }
            return false;
        });
    };
    const auto run = [&](const char* id) {
        api::CommandRequest c;
        c.command = id;
        c.target = 0;
        api::CommandReply r;
        if (!reply_to(real.send(c), r)) r.message = "no reply";
        return r;
    };
    CHECK(run("track.toggle_arm").result == DispatchResult::Ok);
    std::string bytes;
    CHECK(model::serialize(start, model::WriteInfo{"test", 1}, bytes, error));
    const fs::path file = to / "Held.sonora";
    api::ModelRequest as;
    as.action = api::ModelAction::SaveAs;
    as.op = api::wire::encode_save_as(file.string(), 0, bytes);
    g_saver_held = 0;
    g_hold_saver = true;
    const uint64_t as_seq = real.submit(as);
    CHECK(until(real, in, [&]() { return g_saver_held.load() > 0; }));
    for (const char* id : {"transport.record", "transport.toggle_record", "transport.punch"}) {
        const api::CommandReply r = run(id);
        CHECK(r.result == DispatchResult::Failed &&
              r.message == "a Save As is still copying the session to its new folder; record once it has finished");
    }
    CHECK(real.session().recording_take() == 0);
    g_hold_saver = false;
    api::CommandReply done;
    CHECK(reply_to(as_seq, done) && done.result == DispatchResult::Ok);
    CHECK(*real.session().folder() == to.lexically_normal().string());
    CHECK(run("transport.record").result == DispatchResult::Ok);
    CHECK(run("transport.stop").result == DispatchResult::Ok);
}

model::ReplicationUpdate from_wire(const api::ModelUpdate& m);

// ADR-0027 §3 end to end: a track in Write, its fader touched through a
// ParameterChange, rolled and stopped. The pass reaches the replica as one
// "Automation Write" step with the fader's level on a volume lane and the
// static pan on a pan lane; the track falls back to Latch, which an undo of
// the pass leaves alone.
void automation_write_on_the_real_engine() {
    RealEngine real(fresh_dir("automation_write"), {});
    std::string error;
    CHECK(real.connect(error));
    api::Inbox in;
    model::Replica replica;
    std::size_t fed = 0;
    const auto feed = [&]() {
        for (; fed < in.model.size(); ++fed) {
            std::string why;
            CHECK(replica.receive(from_wire(in.model[fed]), why));
        }
    };
    const auto reply_to = [&](uint64_t seq, api::CommandReply& out) {
        const bool got = until(real, in, [&]() {
            for (const auto& r : in.replies) {
                if (r.seq == seq) {
                    out = r;
                    return true;
                }
            }
            return false;
        });
        feed();
        return got;
    };
    CHECK(until(real, in, [&]() { return !in.model.empty(); }));
    feed();
    CHECK(replica.synced());
    if (!replica.synced()) return;
    const model::Id track = replica.current().edit->tracks[0]->id;
    model::TrackMix mix = *replica.current().mix.find(track);
    mix.automation = model::AutomationMode::Write;
    api::ModelRequest m;
    m.action = api::ModelAction::Apply;
    CHECK(model::encode_operation(model::SetMix{mix}, m.op, error));
    api::CommandReply r;
    CHECK(reply_to(real.submit(m), r) && r.result == DispatchResult::Ok);
    CHECK(until(real, in, [&]() {
        return real.session().tracks()[0]->automation() == Track::Automation::Write;
    }));

    api::ParameterChange touch;
    touch.track = 0;
    touch.value = 0.5f;
    touch.gesture = api::Gesture::Touch;
    CHECK(reply_to(real.send(touch), r) && r.result == DispatchResult::Ok);
    CHECK(real.session().tracks()[0]->touched() == 1u << kAutoVolume);
    // A pan out of range is refused by name.
    api::ParameterChange wild;
    wild.track = 0;
    wild.param = api::ParamId::Pan;
    wild.value = 2.0f;
    CHECK(reply_to(real.send(wild), r) && r.result == DispatchResult::Failed);
    CHECK(r.message == "pan must be from -1 to 1");

    api::CommandRequest play;
    play.command = "transport.play";
    CHECK(reply_to(real.send(play), r) && r.result == DispatchResult::Ok);
    CHECK(until(real, in, [&]() { return real.state().transport().playhead >= 4800; }));
    api::CommandRequest stop;
    stop.command = "transport.stop";
    CHECK(reply_to(real.send(stop), r) && r.result == DispatchResult::Ok);
    CHECK(until(real, in, [&]() {
        feed();
        const model::TrackEdit& t = *replica.current().edit->tracks[0];
        return t.lane(model::AutomationParam::Volume) != nullptr &&
               replica.current().mix.find(track)->automation == model::AutomationMode::Latch;
    }));
    const model::TrackEdit& t = *replica.current().edit->tracks[0];
    const model::AutomationLane* vol = t.lane(model::AutomationParam::Volume);
    const model::AutomationLane* pan = t.lane(model::AutomationParam::Pan);
    CHECK(vol != nullptr && pan != nullptr);
    if (vol == nullptr || pan == nullptr) return;
    // In at the static 0 dB, held at the touched -6.02 dB, out at 0 dB.
    bool half = false;
    for (const model::AutomationPoint& p : vol->points) {
        half = half || std::fabs(p.value - 20.0f * std::log10(0.5f)) < 1e-3f;
    }
    CHECK(half);
    CHECK(vol->points.front().value == 0.0f && vol->points.back().value == 0.0f);
    CHECK(vol->points.size() <= 6);
    for (const model::AutomationPoint& p : pan->points) CHECK(p.value == 0.0f);
    CHECK(real.session().automation_write_overruns() == 0);

    api::ModelRequest undo;
    undo.action = api::ModelAction::Undo;
    CHECK(reply_to(real.submit(undo), r) && r.result == DispatchResult::Ok);
    CHECK(until(real, in, [&]() {
        feed();
        return replica.current().edit->tracks[0]->lane(model::AutomationParam::Volume) == nullptr;
    }));
    CHECK(!in.model.empty() && in.model.back().label == "Automation Write");
    CHECK(replica.current().edit->tracks[0]->lane(model::AutomationParam::Pan) == nullptr);
    CHECK(replica.current().mix.find(track)->automation == model::AutomationMode::Latch);
}

// ADR-0373 end to end: a track in WriteTrim with its fader ridden 6 dB
// below the stored static, rolled and stopped. The pass adds the -6 dB to
// the volume lane (none before: written over 0) and writes the pan; the
// static fader is untouched; the track falls back to Trim (Touch/Trim).
// ParamId::VolumeTrim is refused.
void write_trim_on_the_real_engine() {
    RealEngine real(fresh_dir("automation_write_trim"), {});
    std::string error;
    CHECK(real.connect(error));
    api::Inbox in;
    model::Replica replica;
    std::size_t fed = 0;
    const auto feed = [&]() {
        for (; fed < in.model.size(); ++fed) {
            std::string why;
            CHECK(replica.receive(from_wire(in.model[fed]), why));
        }
    };
    const auto reply_to = [&](uint64_t seq, api::CommandReply& out) {
        const bool got = until(real, in, [&]() {
            for (const auto& r : in.replies) {
                if (r.seq == seq) {
                    out = r;
                    return true;
                }
            }
            return false;
        });
        feed();
        return got;
    };
    CHECK(until(real, in, [&]() { return !in.model.empty(); }));
    feed();
    CHECK(replica.synced());
    if (!replica.synced()) return;
    const model::Id track = replica.current().edit->tracks[0]->id;
    model::TrackMix mix = *replica.current().mix.find(track);
    mix.automation = model::AutomationMode::WriteTrim;
    api::ModelRequest m;
    m.action = api::ModelAction::Apply;
    CHECK(model::encode_operation(model::SetMix{mix}, m.op, error));
    api::CommandReply r;
    CHECK(reply_to(real.submit(m), r) && r.result == DispatchResult::Ok);
    CHECK(until(real, in, [&]() {
        return real.session().tracks()[0]->automation() == Track::Automation::WriteTrim;
    }));

    api::ParameterChange trim;
    trim.track = 0;
    trim.param = api::ParamId::VolumeTrim;
    trim.value = 0.5f;
    CHECK(reply_to(real.send(trim), r) && r.result == DispatchResult::Failed);
    CHECK(r.message.find("ADR-0373") != std::string::npos);
    trim.param = api::ParamId::Gain;
    CHECK(reply_to(real.send(trim), r) && r.result == DispatchResult::Ok);
    CHECK(real.session().tracks()[0]->gain() == 0.5f);
    CHECK(real.session().tracks()[0]->static_gain() == 1.0f);

    api::CommandRequest play;
    play.command = "transport.play";
    CHECK(reply_to(real.send(play), r) && r.result == DispatchResult::Ok);
    CHECK(until(real, in, [&]() { return real.state().transport().playhead >= 4800; }));
    api::CommandRequest stop;
    stop.command = "transport.stop";
    CHECK(reply_to(real.send(stop), r) && r.result == DispatchResult::Ok);
    CHECK(until(real, in, [&]() {
        feed();
        const model::TrackEdit& t = *replica.current().edit->tracks[0];
        return t.lane(model::AutomationParam::Volume) != nullptr &&
               replica.current().mix.find(track)->automation == model::AutomationMode::Trim;
    }));
    const model::TrackEdit& t = *replica.current().edit->tracks[0];
    const model::AutomationLane* lane = t.lane(model::AutomationParam::Volume);
    CHECK(t.lane(model::AutomationParam::Pan) != nullptr);
    CHECK(lane != nullptr);
    if (lane == nullptr) return;
    // In at no offset, held at -6.02 dB, out at no offset.
    bool half = false;
    for (const model::AutomationPoint& p : lane->points) {
        half = half || std::fabs(p.value - 20.0f * std::log10(0.5f)) < 1e-3f;
    }
    CHECK(half);
    CHECK(lane->points.front().value == 0.0f && lane->points.back().value == 0.0f);
    CHECK(replica.current().mix.find(track)->gain_db == 0.0f);
    CHECK(real.session().automation_write_overruns() == 0);
}

// #178 review: a Load while rolling does not stop playback, and the new
// session's tracks share engine indices with the old one's. What the rest of
// the roll stamps belongs to a pass begun on the old document, so none of it
// is written into the new one: its Write track gets no lane and stays in
// Write, with no "Automation Write" step.
void a_load_while_rolling_writes_nothing() {
    RealEngine real(fresh_dir("automation_load"), {});
    std::string error;
    CHECK(real.connect(error));
    api::Inbox in;
    model::Replica replica;
    std::size_t fed = 0;
    const auto feed = [&]() {
        for (; fed < in.model.size(); ++fed) {
            std::string why;
            CHECK(replica.receive(from_wire(in.model[fed]), why));
        }
    };
    const auto reply_to = [&](uint64_t seq, api::CommandReply& out) {
        const bool got = until(real, in, [&]() {
            for (const auto& r : in.replies) {
                if (r.seq == seq) {
                    out = r;
                    return true;
                }
            }
            return false;
        });
        feed();
        return got;
    };
    CHECK(until(real, in, [&]() { return !in.model.empty(); }));
    feed();
    CHECK(replica.synced());
    if (!replica.synced()) return;
    const model::Id track = replica.current().edit->tracks[0]->id;
    model::TrackMix mix = *replica.current().mix.find(track);
    mix.automation = model::AutomationMode::Write;
    api::ModelRequest m;
    m.action = api::ModelAction::Apply;
    CHECK(model::encode_operation(model::SetMix{mix}, m.op, error));
    api::CommandReply r;
    CHECK(reply_to(real.submit(m), r) && r.result == DispatchResult::Ok);
    CHECK(until(real, in, [&]() {
        return real.session().tracks()[0]->automation() == Track::Automation::Write;
    }));
    std::string bytes;
    CHECK(model::serialize(replica.current(), model::WriteInfo{"test", 1}, bytes, error));

    api::CommandRequest play;
    play.command = "transport.play";
    CHECK(reply_to(real.send(play), r) && r.result == DispatchResult::Ok);
    // A fader and a pan held through the Load (#178 review): the new
    // session's track 1 is not the one they were holding.
    api::ParameterChange touch;
    touch.track = 0;
    touch.value = 0.5f;
    touch.gesture = api::Gesture::Touch;
    CHECK(reply_to(real.send(touch), r) && r.result == DispatchResult::Ok);
    touch.param = api::ParamId::Pan;
    touch.value = 0.25f;
    CHECK(reply_to(real.send(touch), r) && r.result == DispatchResult::Ok);
    CHECK(real.session().tracks()[0]->touched() == ((1u << kAutoVolume) | (1u << kAutoPan)));
    CHECK(until(real, in, [&]() { return real.state().transport().playhead >= 4800; }));
    api::ModelRequest load;
    load.action = api::ModelAction::Load;
    load.op = api::wire::encode_load("", bytes);
    CHECK(reply_to(real.submit(load), r) && r.result == DispatchResult::Ok);
    CHECK(real.session().tracks()[0]->touched() == 0);
    CHECK(real.session().transport().state() == sonora::TransportState::Rolling);
    const uint64_t loaded_at = real.state().transport().playhead;
    // The new plan in place and writing for a while.
    CHECK(until(real, in, [&]() {
        return real.state().transport().playhead >= loaded_at + 9600 &&
               real.session().tracks()[0]->automation() == Track::Automation::Write;
    }));
    CHECK(until(real, in, [&]() { return real.state().transport().playhead >= loaded_at + 19200; }));
    const std::size_t updates = in.model.size();
    api::CommandRequest stop;
    stop.command = "transport.stop";
    CHECK(reply_to(real.send(stop), r) && r.result == DispatchResult::Ok);
    CHECK(until(real, in, [&]() { return real.session().automation_passes_ended() >= 1; }));
    std::this_thread::sleep_for(std::chrono::milliseconds(300));
    real.poll(in);
    feed();
    for (std::size_t i = updates; i < in.model.size(); ++i) {
        CHECK(in.model[i].label != "Automation Write");
    }
    const model::TrackEdit& t = *replica.current().edit->tracks[0];
    CHECK(t.lane(model::AutomationParam::Volume) == nullptr);
    CHECK(t.lane(model::AutomationParam::Pan) == nullptr);
    CHECK(replica.current().mix.find(track)->automation == model::AutomationMode::Write);
    CHECK(real.session().automation_write_overruns() == 0);
}

// ADR-0027 §8 slice 2: a Play and a Load back to back. The roll begins on
// the old document's plan after the Load was taken, so the pass number the
// Load saw is the one before it; the pass is dropped by the plan it began
// on, and nothing it stamps lands on the new session. The audio thread is
// stalled until the Load is in, and the reader held, so the roll begins on
// the old plan every time.
void play_then_load_writes_nothing() {
    RealEngine real(fresh_dir("automation_play_load"), {});
    std::string error;
    CHECK(real.connect(error));
    api::Inbox in;
    model::Replica replica;
    std::size_t fed = 0;
    const auto feed = [&]() {
        for (; fed < in.model.size(); ++fed) {
            std::string why;
            CHECK(replica.receive(from_wire(in.model[fed]), why));
        }
    };
    const auto reply_to = [&](uint64_t seq, api::CommandReply& out) {
        const bool got = until(real, in, [&]() {
            for (const auto& r : in.replies) {
                if (r.seq == seq) {
                    out = r;
                    return true;
                }
            }
            return false;
        });
        feed();
        return got;
    };
    CHECK(until(real, in, [&]() { return !in.model.empty(); }));
    feed();
    CHECK(replica.synced());
    if (!replica.synced()) return;
    const model::Id track = replica.current().edit->tracks[0]->id;
    model::TrackMix mix = *replica.current().mix.find(track);
    mix.automation = model::AutomationMode::Write;
    api::ModelRequest m;
    m.action = api::ModelAction::Apply;
    CHECK(model::encode_operation(model::SetMix{mix}, m.op, error));
    api::CommandReply r;
    CHECK(reply_to(real.submit(m), r) && r.result == DispatchResult::Ok);
    CHECK(until(real, in, [&]() {
        return real.session().tracks()[0]->automation() == Track::Automation::Write;
    }));
    std::string bytes;
    CHECK(model::serialize(replica.current(), model::WriteInfo{"test", 1}, bytes, error));
    const uint64_t passes = real.session().automation_pass();

    real.audio().set_stalled(true);
    api::CommandRequest play;
    play.command = "transport.play";
    CHECK(reply_to(real.send(play), r) && r.result == DispatchResult::Ok);
    CHECK(until(real, in, [&]() {
        return real.session().transport().state() == sonora::TransportState::Rolling;
    }));
    real.hold_reader(true);
    api::ModelRequest load;
    load.action = api::ModelAction::Load;
    load.op = api::wire::encode_load("", bytes);
    CHECK(reply_to(real.submit(load), r) && r.result == DispatchResult::Ok);
    CHECK(real.session().automation_pass() == passes);
    real.audio().set_stalled(false);
    CHECK(until(real, in, [&]() { return real.session().automation_pass() == passes + 1; }));
    const uint64_t rolled_at = real.state().transport().playhead;
    CHECK(until(real, in, [&]() { return real.state().transport().playhead >= rolled_at + 4800; }));
    real.hold_reader(false);
    CHECK(until(real, in, [&]() { return real.state().transport().playhead >= rolled_at + 14400; }));
    api::CommandRequest stop;
    stop.command = "transport.stop";
    CHECK(reply_to(real.send(stop), r) && r.result == DispatchResult::Ok);
    CHECK(until(real, in, [&]() { return real.session().automation_passes_ended() > passes; }));
    std::this_thread::sleep_for(std::chrono::milliseconds(300));
    real.poll(in);
    feed();
    for (const api::ModelUpdate& u : in.model) CHECK(u.label != "Automation Write");
    const model::TrackEdit& t = *replica.current().edit->tracks[0];
    CHECK(t.lane(model::AutomationParam::Volume) == nullptr);
    CHECK(t.lane(model::AutomationParam::Pan) == nullptr);
    CHECK(replica.current().mix.find(track)->automation == model::AutomationMode::Write);
}

// #252 Opus review: a pass whose every lane is dropped over
// kMaxAutomationPoints left its Write track in Write, so the next Play
// would have written over the old lanes again. Both lanes hold one point
// short of the cap, later than the ride: the ride's points overfill each.
// The track falls back to Latch anyway, the lanes are kept as they were,
// and each is named in a held notice.
void a_pass_with_every_lane_dropped_leaves_write() {
    RealEngine real(fresh_dir("automation_overfull"), {});
    std::string error;
    CHECK(real.connect(error));
    api::Inbox in;
    model::Replica replica;
    std::size_t fed = 0;
    const auto feed = [&]() {
        for (; fed < in.model.size(); ++fed) {
            std::string why;
            CHECK(replica.receive(from_wire(in.model[fed]), why));
        }
    };
    const auto reply_to = [&](uint64_t seq, api::CommandReply& out) {
        const bool got = until(real, in, [&]() {
            for (const auto& r : in.replies) {
                if (r.seq == seq) {
                    out = r;
                    return true;
                }
            }
            return false;
        });
        feed();
        return got;
    };
    CHECK(until(real, in, [&]() { return !in.model.empty(); }));
    feed();
    CHECK(replica.synced());
    if (!replica.synced()) return;
    const model::Id track = replica.current().edit->tracks[0]->id;
    constexpr std::size_t kOld = model::kMaxAutomationPoints - 1;
    model::EditAutomation vol{track, model::AutomationParam::Volume, 0, model::kMaxInteger, {}};
    model::EditAutomation pan{track, model::AutomationParam::Pan, 0, model::kMaxInteger, {}};
    for (std::size_t i = 0; i < kOld; ++i) {
        // A 40 dB and full-width zigzag: no thinning flattens it.
        const model::Frames f = 1'000'000 + static_cast<model::Frames>(i) * 4;
        vol.points.push_back({f, i % 2 == 0 ? -40.0f : 0.0f});
        pan.points.push_back({f, i % 2 == 0 ? -1.0f : 1.0f});
    }
    api::CommandReply r;
    for (const model::EditAutomation& lane : {vol, pan}) {
        api::ModelRequest m;
        m.action = api::ModelAction::Apply;
        CHECK(model::encode_operation(lane, m.op, error));
        CHECK(reply_to(real.submit(m), r) && r.result == DispatchResult::Ok);
    }
    model::TrackMix mix = *replica.current().mix.find(track);
    mix.automation = model::AutomationMode::Write;
    api::ModelRequest m;
    m.action = api::ModelAction::Apply;
    CHECK(model::encode_operation(model::SetMix{mix}, m.op, error));
    CHECK(reply_to(real.submit(m), r) && r.result == DispatchResult::Ok);
    CHECK(until(real, in, [&]() {
        return real.session().tracks()[0]->automation() == Track::Automation::Write;
    }));

    const std::size_t events = in.events.size();
    api::CommandRequest play;
    play.command = "transport.play";
    CHECK(reply_to(real.send(play), r) && r.result == DispatchResult::Ok);
    CHECK(until(real, in, [&]() { return real.state().transport().playhead >= 4800; }));
    api::CommandRequest stop;
    stop.command = "transport.stop";
    CHECK(reply_to(real.send(stop), r) && r.result == DispatchResult::Ok);
    CHECK(until(real, in, [&]() {
        feed();
        return replica.current().mix.find(track)->automation == model::AutomationMode::Latch;
    }));
    const model::TrackEdit& t = *replica.current().edit->tracks[0];
    const model::AutomationLane* v = t.lane(model::AutomationParam::Volume);
    const model::AutomationLane* p = t.lane(model::AutomationParam::Pan);
    CHECK(v != nullptr && v->points.size() == kOld);
    CHECK(p != nullptr && p->points.size() == kOld);
    for (const api::ModelUpdate& u : in.model) CHECK(u.label != "Automation Write");
    int named = 0;
    for (std::size_t i = events; i < in.events.size(); ++i) {
        const api::EngineEvent& e = in.events[i];
        if (e.kind == api::EventKind::Notice && e.text.find("was not kept") != std::string::npos) {
            ++named;
        }
    }
    CHECK(named == 2);
}

// #262 review N1: a pass write is its plan row's document track's, not the
// track on that row when the write is drained. B, engine track 1, latched
// while rolling; then `op` (a reorder or B's removal) is applied with the
// reader held, so the old plan, B still on row 1, plays on for 0.2 s after
// the document has changed. `check` gets the replica once the pass is in,
// and the playhead the new plan was seen at.
template <typename Op, typename Check>
void latched_pass_through(const char* name, Op make_op, Check check) {
    RealEngine real(fresh_dir(name), {});
    std::string error;
    CHECK(real.connect(error));
    api::Inbox in;
    model::Replica replica;
    std::size_t fed = 0;
    const auto feed = [&]() {
        for (; fed < in.model.size(); ++fed) {
            std::string why;
            CHECK(replica.receive(from_wire(in.model[fed]), why));
        }
    };
    const auto reply_to = [&](uint64_t seq, api::CommandReply& out) {
        const bool got = until(real, in, [&]() {
            for (const auto& r : in.replies) {
                if (r.seq == seq) {
                    out = r;
                    return true;
                }
            }
            return false;
        });
        feed();
        return got;
    };
    CHECK(until(real, in, [&]() { return !in.model.empty(); }));
    feed();
    CHECK(replica.synced());
    if (!replica.synced() || replica.current().edit->tracks.size() < 2) return;
    std::vector<model::Id> ids;
    for (const auto& t : replica.current().edit->tracks) ids.push_back(t->id);
    model::TrackMix mix = *replica.current().mix.find(ids[1]);
    mix.automation = model::AutomationMode::Latch;
    api::ModelRequest m;
    m.action = api::ModelAction::Apply;
    CHECK(model::encode_operation(model::SetMix{mix}, m.op, error));
    api::CommandReply r;
    CHECK(reply_to(real.submit(m), r) && r.result == DispatchResult::Ok);
    CHECK(until(real, in, [&]() {
        return real.session().tracks()[1]->automation() == Track::Automation::Latch;
    }));

    api::CommandRequest play;
    play.command = "transport.play";
    CHECK(reply_to(real.send(play), r) && r.result == DispatchResult::Ok);
    CHECK(until(real, in, [&]() {
        return real.session().transport().state() == sonora::TransportState::Rolling;
    }));
    api::ParameterChange touch;
    touch.track = 1;
    touch.value = 0.5f;
    touch.gesture = api::Gesture::Touch;
    CHECK(reply_to(real.send(touch), r) && r.result == DispatchResult::Ok);
    const uint64_t touched_at = real.state().transport().playhead;
    CHECK(until(real, in, [&]() { return real.state().transport().playhead >= touched_at + 4800; }));
    touch.gesture = api::Gesture::Release;
    CHECK(reply_to(real.send(touch), r) && r.result == DispatchResult::Ok);
    CHECK(until(real, in, [&]() { return real.session().tracks()[1]->touched() == 0; }));

    real.hold_reader(true);
    // Compared, never read through: the plan is the audio thread's.
    const void* const published = real.session().plans().current();
    m.op.clear();
    CHECK(model::encode_operation(make_op(ids), m.op, error));
    CHECK(reply_to(real.submit(m), r) && r.result == DispatchResult::Ok);
    const uint64_t held_at = real.state().transport().playhead;
    CHECK(until(real, in, [&]() { return real.state().transport().playhead >= held_at + 9600; }));
    // Still the old plan: every write so far was stamped on B's old row.
    CHECK(real.session().plans().current() == published);
    real.hold_reader(false);
    CHECK(until(real, in, [&]() {
        return real.session().plans().current() != published;
    }));
    const uint64_t moved_at = real.state().transport().playhead;
    CHECK(until(real, in, [&]() { return real.state().transport().playhead >= moved_at + 9600; }));
    api::CommandRequest stop;
    stop.command = "transport.stop";
    CHECK(reply_to(real.send(stop), r) && r.result == DispatchResult::Ok);
    CHECK(until(real, in, [&]() { return real.session().automation_passes_ended() >= 1; }));
    std::this_thread::sleep_for(std::chrono::milliseconds(300));
    real.poll(in);
    feed();
    check(real, replica.current(), ids, static_cast<model::Frames>(moved_at));
    CHECK(real.session().automation_write_overruns() == 0);
}

const model::AutomationLane* volume_lane(const model::Snapshot& doc, model::Id id) {
    for (const auto& t : doc.edit->tracks) {
        if (t->id == id) return t->lane(model::AutomationParam::Volume);
    }
    return nullptr;
}

// B over A while B's latch rides: all of it lands in B's volume lane, from
// the touch to the stop, and every other track's lanes stay empty.
void a_reorder_while_latched_files_the_ride_under_its_track() {
    latched_pass_through(
        "automation_reorder",
        [](const std::vector<model::Id>& ids) {
            std::vector<model::Id> order = ids;
            std::swap(order[0], order[1]);
            return model::ReorderTracks{order};
        },
        [](RealEngine& real, const model::Snapshot& doc, const std::vector<model::Id>& ids,
           model::Frames moved_at) {
            for (std::size_t i = 0; i < ids.size(); ++i) {
                if (i == 1) continue;
                CHECK(volume_lane(doc, ids[i]) == nullptr);
                for (const auto& t : doc.edit->tracks) {
                    if (t->id == ids[i]) CHECK(t->lane(model::AutomationParam::Pan) == nullptr);
                }
            }
            const model::AutomationLane* b = volume_lane(doc, ids[1]);
            CHECK(b != nullptr);
            if (b == nullptr) return;
            // In at the touch, held through the old plan's blocks and the
            // new plan's, to the stop.
            const float half = 20.0f * std::log10(0.5f);
            bool held = false;
            for (const model::AutomationPoint& p : b->points) {
                held = held || std::fabs(p.value - half) < 1e-3f;
            }
            CHECK(held);
            CHECK(!b->points.empty() && b->points.back().at >= moved_at);
            CHECK(real.engine().server().automation_writes_orphaned() == 0);
        });
}

// B removed while its latch rides: what the old plan stamped for it is
// dropped and counted, never filed under the track that takes its row.
void a_removal_while_latched_drops_the_ride() {
    latched_pass_through(
        "automation_remove",
        [](const std::vector<model::Id>& ids) { return model::RemoveTrack{ids[1]}; },
        [](RealEngine& real, const model::Snapshot& doc, const std::vector<model::Id>& ids,
           model::Frames) {
            for (const auto& t : doc.edit->tracks) {
                CHECK(t->id != ids[1]);
                CHECK(t->lane(model::AutomationParam::Volume) == nullptr);
                CHECK(t->lane(model::AutomationParam::Pan) == nullptr);
            }
            CHECK(real.engine().server().automation_writes_orphaned() > 0);
        });
}

// ADR-0027 §8 slice 4: Touch on a track with no lane, ridden to +6 dB while
// rolling and released. The release puts the document's static (0 dB, never
// committed) back in the gain atomic for the audio thread to glide to; the
// pass's lane returns to it; the static is still 0 dB. Stopped, a Touch
// release leaves the atomic where the ride put it (the client saves it).
void a_touch_release_returns_to_the_static_value() {
    RealEngine real(fresh_dir("automation_touch_return"), {});
    std::string error;
    CHECK(real.connect(error));
    api::Inbox in;
    model::Replica replica;
    std::size_t fed = 0;
    const auto feed = [&]() {
        for (; fed < in.model.size(); ++fed) {
            std::string why;
            CHECK(replica.receive(from_wire(in.model[fed]), why));
        }
    };
    const auto ok = [&](uint64_t seq) {
        bool good = false;
        CHECK(until(real, in, [&]() {
            for (const auto& r : in.replies) {
                if (r.seq == seq) {
                    good = r.result == DispatchResult::Ok;
                    return true;
                }
            }
            return false;
        }));
        feed();
        return good;
    };
    CHECK(until(real, in, [&]() { return !in.model.empty(); }));
    feed();
    CHECK(replica.synced());
    if (!replica.synced() || replica.current().edit->tracks.size() < 2) return;
    const model::Id id = replica.current().edit->tracks[1]->id;
    model::TrackMix mix = *replica.current().mix.find(id);
    CHECK(mix.gain_db == 0.0f);
    mix.automation = model::AutomationMode::Touch;
    api::ModelRequest m;
    m.action = api::ModelAction::Apply;
    CHECK(model::encode_operation(model::SetMix{mix}, m.op, error));
    CHECK(ok(real.submit(m)));
    Track& track = *real.session().tracks()[1];
    CHECK(until(real, in, [&]() { return track.automation() == Track::Automation::Touch; }));

    const float ride = std::pow(10.0f, 6.0f / 20.0f);
    api::ParameterChange touch;
    touch.track = 1;
    touch.value = ride;
    touch.gesture = api::Gesture::Touch;
    CHECK(ok(real.send(touch)));
    touch.gesture = api::Gesture::Release;
    CHECK(ok(real.send(touch)));
    CHECK(track.touched() == 0 && track.gain() == ride);   // stopped: the ride stays

    touch.gesture = api::Gesture::Move;
    touch.value = 1.0f;
    CHECK(ok(real.send(touch)));
    api::CommandRequest play;
    play.command = "transport.play";
    CHECK(ok(real.send(play)));
    CHECK(until(real, in, [&]() {
        return real.session().transport().state() == sonora::TransportState::Rolling;
    }));
    touch.value = ride;
    touch.gesture = api::Gesture::Touch;
    CHECK(ok(real.send(touch)));
    // A ride moves the played value only: the audio thread returns to the
    // static whichever of the two it reads at the release.
    CHECK(track.gain() == ride && track.static_gain() == 1.0f);
    const uint64_t touched_at = real.state().transport().playhead;
    CHECK(until(real, in, [&]() { return real.state().transport().playhead >= touched_at + 4800; }));
    touch.gesture = api::Gesture::Release;
    CHECK(ok(real.send(touch)));
    CHECK(track.touched() == 0 && track.gain() == 1.0f && track.static_gain() == 1.0f);
    const uint64_t released_at = real.state().transport().playhead;
    CHECK(until(real, in, [&]() {
        return real.state().transport().playhead >= released_at + 2 * 12000;
    }));
    api::CommandRequest stop;
    stop.command = "transport.stop";
    CHECK(ok(real.send(stop)));
    CHECK(until(real, in, [&]() { return real.session().automation_passes_ended() >= 1; }));
    CHECK(until(real, in, [&]() {
        feed();
        return volume_lane(replica.current(), id) != nullptr;
    }));
    const model::AutomationLane* lane = volume_lane(replica.current(), id);
    if (lane == nullptr || lane->points.empty()) return;
    // Up to the ride, and back down to the untouched static at the end.
    float top = -1000.0f;
    for (const auto& p : lane->points) top = std::max(top, p.value);
    CHECK(std::fabs(top - 6.0f) < 0.01f);
    CHECK(std::fabs(lane->points.back().value) < 0.01f);
    CHECK(replica.current().mix.find(id)->gain_db == 0.0f);
}

// ADR-0016 end to end: with the document's loop range set, transport.record
// starts a loop take; while it records, a SetSettings that moves the loop
// range or clears it is refused by name, as is opening a session, and any
// other setting still applies; stopped after a wrap, its passes reach the
// interface's replica on playlists of their own.
void loop_record_on_the_real_engine() {
    RealEngine real(fresh_dir("loop_record"), {});
    std::string error;
    CHECK(real.connect(error));
    api::Inbox in;
    model::Replica replica;
    std::size_t fed = 0;
    const auto feed = [&]() {
        for (; fed < in.model.size(); ++fed) {
            std::string why;
            CHECK(replica.receive(from_wire(in.model[fed]), why));
        }
    };
    const auto reply_to = [&](uint64_t seq, api::CommandReply& out) {
        const bool got = until(real, in, [&]() {
            for (const auto& r : in.replies) {
                if (r.seq == seq) {
                    out = r;
                    return true;
                }
            }
            return false;
        });
        feed();
        return got;
    };
    CHECK(until(real, in, [&]() { return !in.model.empty(); }));
    feed();
    CHECK(replica.synced());
    if (!replica.synced()) return;
    const auto settings = [&](std::array<model::Frames, 2> loop, model::Frames post_roll) {
        model::SessionSettings st = replica.current().settings;
        st.transport.loop = loop;
        st.transport.loop_record = true;
        st.transport.pre_roll = 0;
        st.transport.post_roll = post_roll;
        api::ModelRequest m;
        m.action = api::ModelAction::Apply;
        std::string e;
        model::encode_operation(model::SetSettings{st}, m.op, e);
        api::CommandReply r;
        reply_to(real.submit(m), r);
        return r;
    };
    // One second of loop from the first second; no pre-roll.
    CHECK(settings({48000, 96000}, 48000).result == DispatchResult::Ok);
    // The session's round trip reaches the loop take (ADR-0019 §4).
    constexpr uint32_t kLatency = 240;
    CHECK(real.session().set_input_latency(kLatency, &error));
    api::CommandReply r;
    api::CommandRequest arm;
    arm.command = "track.toggle_arm";
    arm.target = 0;
    CHECK(reply_to(real.send(arm), r) && r.result == DispatchResult::Ok);
    api::CommandRequest rec;
    rec.command = "transport.record";
    CHECK(reply_to(real.send(rec), r) && r.result == DispatchResult::Ok);
    CHECK(until(real, in, [&]() {
        return real.state().transport().state == api::TransportState::Recording;
    }));
    CHECK(real.session().loop_take_running());

    r = settings({48000, 100000}, 48000);
    CHECK(r.result == DispatchResult::Failed);
    CHECK(r.message.find("the loop range cannot change while loop record runs (from frame "
                         "48000 to frame 96000)") != std::string::npos);
    CHECK(settings({0, 0}, 48000).result == DispatchResult::Failed);
    CHECK(settings({48000, 96000}, 24000).result == DispatchResult::Ok);
    api::ModelRequest load;
    load.action = api::ModelAction::Load;
    CHECK(model::serialize(replica.current(), model::WriteInfo{"test", 1}, load.op, error));
    load.op = api::wire::encode_load("", load.op);
    CHECK(reply_to(real.submit(load), r) && r.result == DispatchResult::Failed);
    CHECK(r.message.find("while loop record runs") != std::string::npos);
    // Nor can either loop mode change under the take's wraps, by a command
    // or by a SetSettings: every screen would show a mode the take is not in.
    for (const char* id :
         {"transport.toggle_loop", "transport.toggle_loop_record", "transport.toggle_cycle"}) {
        api::CommandRequest toggle;
        toggle.command = id;
        CHECK(reply_to(real.send(toggle), r) && r.result == DispatchResult::Failed);
        CHECK(r.message.find("cannot change while loop record runs") != std::string::npos);
    }
    api::CommandRequest cycle_selection;
    cycle_selection.command = "transport.cycle_selection";
    cycle_selection.argument = "24000-36000";
    CHECK(reply_to(real.send(cycle_selection), r) && r.result == DispatchResult::Failed);
    CHECK(r.message.find("cannot change while loop record runs") != std::string::npos);
    const auto modes = [&](bool playback, bool record) {
        model::SessionSettings st = replica.current().settings;
        st.transport.loop_playback = playback;
        st.transport.loop_record = record;
        api::ModelRequest m;
        m.action = api::ModelAction::Apply;
        std::string e;
        model::encode_operation(model::SetSettings{st}, m.op, e);
        api::CommandReply reply;
        reply_to(real.submit(m), reply);
        return reply;
    };
    r = modes(true, true);
    CHECK(r.result == DispatchResult::Failed);
    CHECK(r.message.find("loop playback cannot change while loop record runs") !=
          std::string::npos);
    r = modes(false, false);
    CHECK(r.result == DispatchResult::Failed);
    CHECK(r.message.find("the record mode cannot change while loop record runs") !=
          std::string::npos);
    feed();
    CHECK(!replica.current().settings.transport.loop_playback);
    CHECK(replica.current().settings.transport.loop_record);

    // Past B, so the take has a whole pass.
    CHECK(until(real, in, [&]() {
        const uint64_t p = real.state().transport().playhead;
        return p >= 48000 && p < 60000 && real.session().take_origin() == 48000;
    }));
    std::this_thread::sleep_for(std::chrono::milliseconds(1100));
    api::CommandRequest stop;
    stop.command = "transport.stop";
    CHECK(reply_to(real.send(stop), r) && r.result == DispatchResult::Ok);
    CHECK(until(real, in, [&]() {
        feed();
        return replica.synced() && replica.current().edit->tracks[0]->playlists.size() >= 3;
    }));
    const model::TrackEdit& t = *replica.current().edit->tracks[0];
    if (t.playlists.size() < 3) return;
    CHECK(t.playlists[1]->name == t.name + ".T1.P1");
    CHECK(t.playlists[1]->regions.size() == 1);
    CHECK(t.playlists[1]->regions[0].position == 48000);
    CHECK(t.playlists[1]->regions[0].length == 48000);
    // The pass is on the active playlist too.
    for (const auto& p : t.playlists) {
        if (p->id == t.active_playlist) CHECK(p->regions.size() == 1);
    }
    std::size_t recorded = 0;
    for (const model::Source& src : replica.current().sources->sources) {
        if (src.kind != model::SourceKind::Recorded) continue;
        ++recorded;
        CHECK(src.latency_compensation == kLatency);
    }
    CHECK(recorded >= 1);
}

model::ReplicationUpdate from_wire(const api::ModelUpdate& m) {
    model::ReplicationUpdate u;
    // The two enums list the same kinds in the same order.
    u.kind = static_cast<model::ReplicationUpdate::Kind>(m.kind);
    u.part_count = m.part_count;
    u.part_bytes = m.part_bytes;
    u.revision = m.revision;
    u.undo_floor = m.undo_floor;
    u.next_id = m.next_id;
    u.bytes = m.bytes;
    u.label = m.label;
    return u;
}

// A Snapshot far over one datagram (an AF_UNIX send buffer is about
// 208 KiB by default) crosses whole, in frames, and a replica that resyncs
// from it undoes and redoes with the engine.
void large_snapshot_crosses_in_frames() {
    RealEngine real(fresh_dir("large_snapshot"), {});
    std::string error;
    CHECK(real.connect(error));
    api::Inbox in;
    model::Replica replica;
    std::size_t fed = 0;
    std::string replica_error;
    const auto feed = [&]() {
        for (; fed < in.model.size(); ++fed) {
            std::string why;
            if (!replica.receive(from_wire(in.model[fed]), why)) replica_error = why;
        }
    };
    const auto settle = [&](std::size_t updates) {
        const bool ok = until(real, in, [&]() { return in.model.size() >= updates; });
        feed();
        return ok;
    };
    CHECK(settle(1));
    CHECK(replica.synced());
    uint64_t next_id = replica.current().next_id;
    // Each step's marker list holds every marker so far, so the window
    // grows with the square of the count.
    constexpr int kMarkers = 80;
    for (int i = 0; i < kMarkers; ++i) {
        model::AddMarker add;
        add.marker.id = next_id++;
        add.marker.position = 48000 * i;
        add.marker.name = "marker " + std::to_string(i) + " " + std::string(400, 'x');
        api::ModelRequest m;
        CHECK(model::encode_operation(add, m.op, error));
        real.submit(m);
    }
    CHECK(settle(1 + kMarkers));
    api::ModelRequest resync;
    resync.action = api::ModelAction::Resync;
    real.submit(resync);
    CHECK(settle(2 + kMarkers));
    CHECK(in.model.size() == 2 + kMarkers);
    const api::ModelUpdate& snap = in.model.back();
    CHECK(snap.kind == api::ModelUpdateKind::Snapshot);
    constexpr std::size_t kRoom = api::wire::kMaxFrameBytes - api::wire::kFrameHeaderBytes;
    std::printf("  a Snapshot of %zu bytes crossed in %zu frames\n", snap.bytes.size(),
                (snap.bytes.size() + kRoom - 1) / kRoom);
    CHECK(snap.bytes.size() > 4 * api::wire::kMaxFrameBytes);
    CHECK(replica.synced() && replica_error.empty());
    CHECK(replica.can_undo());
    api::ModelRequest undo;
    undo.action = api::ModelAction::Undo;
    for (int i = 0; i < 5; ++i) real.submit(undo);
    CHECK(settle(7 + kMarkers));
    CHECK(replica.synced() && replica_error.empty());
    CHECK(replica.current().edit->markers->markers.size() == kMarkers - 5);
}

void housekeeping_and_early_events() {
    std::atomic<int> runs{0};
    EngineControlServer::Options opts;
    opts.housekeeping_period_ns = 10'000'000;
    opts.housekeeping = [&runs](EngineControlServer& server) {
        if (runs.fetch_add(1) == 0) {
            api::EngineEvent e;
            e.kind = api::EventKind::InputsMissing;
            e.text = "nothing is connected";
            server.post_event(e);
            server.set_inputs_connected(0, true);
        }
    };
    RealEngine real(fresh_dir("housekeeping"), opts);
    api::EngineEvent early;
    early.kind = api::EventKind::Notice;
    early.text = "recording from Built-in Audio Pro (onboard): no USB interface found";
    real.engine().server().post_event(early);
    std::string error;
    CHECK(real.connect(error));
    api::Inbox in;
    // The standing SessionFolder (ADR-0018 §4), Latency (ADR-0019) and
    // LtcSync (ADR-0124) are not what this is about.
    const auto said = [&]() {
        std::vector<api::EngineEvent> out;
        for (const auto& e : in.events) {
            if (e.kind != api::EventKind::SessionFolder && e.kind != api::EventKind::Latency &&
                e.kind != api::EventKind::LtcSync) {
                out.push_back(e);
            }
        }
        return out;
    };
    CHECK(until(real, in, [&]() { return said().size() >= 2; }));
    CHECK(said().size() >= 2 && said()[0].kind == api::EventKind::Notice &&
          said()[0].text == early.text);
    CHECK(said().size() >= 2 && said()[1].kind == api::EventKind::InputsMissing);
    CHECK(until(real, in, [&]() {
        return (real.state().transport().health_flags & api::kHealthNoInputs) != 0;
    }));
    CHECK(runs.load() >= 1);
}

// The events a client attaching now is greeted with: every one that stands.
std::vector<api::EngineEvent> late_greeting(RealEngine& real, api::Inbox& in) {
    struct Got {
        std::mutex mutex;
        std::vector<std::string> frames;
    };
    auto got = std::make_shared<Got>();
    EngineControlServer& server = real.engine().server();
    const auto id = server.attach(
        [got](EngineControlServer::Frame frame) {
            std::lock_guard<std::mutex> lock(got->mutex);
            got->frames.push_back(*frame);
        },
        {});
    const auto received = [&got]() {
        std::vector<std::string> frames;
        {
            std::lock_guard<std::mutex> lock(got->mutex);
            frames = got->frames;
        }
        api::wire::Reassembler reassembler;
        api::Inbox late;
        std::string message, error;
        for (const std::string& f : frames) {
            if (reassembler.add(f, message, error) == api::wire::Reassembler::Result::Complete) {
                api::wire::decode_into(message, late, error);
            }
        }
        return late;
    };
    // The control thread takes the attach before a request delivered after
    // it, so once that request is answered the greeting has been sent.
    const auto round_trip = [&]() {
        api::CommandRequest r;
        r.command = "no.such.command";
        const uint64_t seq = real.send(r);
        return until(real, in, [&]() {
            for (const auto& reply : in.replies) {
                if (reply.seq == seq) return true;
            }
            return false;
        });
    };
    CHECK(round_trip());
    // Sent, but the catalog and the standing events wait behind the
    // Snapshot, which another thread encodes; the turn that releases them
    // writes them all, so once the catalog is here, a second round trip
    // answers after the rest.
    const auto end = Clock::now() + std::chrono::seconds(2);
    while (received().catalogs.empty() && Clock::now() < end) {
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    CHECK(!received().catalogs.empty());
    CHECK(round_trip());
    server.detach(id);
    return received().events;
}

std::size_t plugin_faults_in(const std::vector<api::EngineEvent>& events) {
    std::size_t n = 0;
    for (const auto& e : events) n += e.kind == api::EventKind::PluginFault ? 1 : 0;
    return n;
}

// Until engine/plugin_client lands this engine hosts nothing, and says so
// at every door: an empty catalog, NotImplemented for whatever would start
// a host, the health flag, and every insert of a session it opens shown
// faulted with a PluginFault for each active one (ADR-0012 §5.5: "never
// silently dry").
void no_plugin_hosting_yet() {
    RealEngine real(fresh_dir("plugins"), {});
    std::string error;
    CHECK(real.connect(error));
    api::Inbox in;
    model::Replica replica;
    std::size_t fed = 0;
    const auto feed = [&]() {
        for (; fed < in.model.size(); ++fed) {
            const api::ModelUpdate& m = in.model[fed];
            model::ReplicationUpdate u;
            // The two enums list the same kinds in the same order.
            u.kind = static_cast<model::ReplicationUpdate::Kind>(m.kind);
            u.part_count = m.part_count;
            u.part_bytes = m.part_bytes;
            u.revision = m.revision;
            u.undo_floor = m.undo_floor;
            u.next_id = m.next_id;
            u.bytes = m.bytes;
            u.label = m.label;
            std::string why;
            CHECK(replica.receive(u, why));
        }
        return replica.synced();
    };
    const auto reply_to = [&](uint64_t seq, api::CommandReply& out) {
        const bool got = until(real, in, [&]() {
            for (const auto& r : in.replies) {
                if (r.seq == seq) {
                    out = r;
                    return true;
                }
            }
            return false;
        });
        feed();
        return got;
    };
    CHECK(until(real, in, [&]() { return feed() && !in.catalogs.empty(); }));
    CHECK(!in.catalogs.empty() && in.catalogs[0].plugins.empty());
    CHECK(until(real, in, [&]() {
        return (real.state().transport().health_flags & api::kHealthPluginsDisabled) != 0;
    }));
    if (!replica.synced()) return;

    const model::PluginRef ref{model::PluginFormat::Lv2, "http://gareus.org/oss/lv2/dpl#mono",
                               "x42-dpl", "0.9.2"};
    model::AddInsert add;
    add.track = replica.current().edit->tracks[0]->id;
    add.insert = replica.current().next_id;
    add.plugin = ref;
    api::ModelRequest m;
    m.action = api::ModelAction::Apply;
    CHECK(model::encode_operation(add, m.op, error));
    api::CommandReply r;
    CHECK(reply_to(real.submit(m), r));
    CHECK(r.result == DispatchResult::NotImplemented);
    CHECK(r.message.find("engine/plugin_client") != std::string::npos);
    api::PluginParameterChange c;
    c.insert = add.insert;
    c.key = "threshold";
    CHECK(reply_to(real.send(c), r));
    CHECK(r.result == DispatchResult::NotImplemented);

    // A session that already holds inserts opens: recording must not depend
    // on a plugin. Both are kept and shown faulted; the active one is named.
    model::Snapshot doc = replica.current();
    auto edit = std::make_shared<model::EditState>(*doc.edit);
    auto track = std::make_shared<model::TrackEdit>(*edit->tracks[0]);
    const model::Id active = doc.next_id;
    const model::Id inactive = doc.next_id + 1;
    track->inserts = {model::Insert{active, 0, ref, true}, model::Insert{inactive, 4, ref, false}};
    edit->tracks[0] = track;
    doc.edit = edit;
    doc.mix.inserts = {model::InsertMix{active, true, {}, {}},
                       model::InsertMix{inactive, false, {}, {}}};
    doc.next_id += 2;
    std::string bytes;
    CHECK(model::serialize(doc, model::WriteInfo{"test", 1}, bytes, error));
    m.action = api::ModelAction::Load;
    m.op = api::wire::encode_load("", bytes);
    const std::size_t events = in.events.size();
    CHECK(reply_to(real.submit(m), r) && r.result == DispatchResult::Ok);
    // The insert state and the PluginFault event travel separately: the state
    // can be visible before the event is delivered, so wait for both.
    CHECK(until(real, in, [&]() {
        const api::TrackSnapshot t = real.state().track(0);
        if (!t.inserts[0].present() || !t.inserts[4].present()) return false;
        for (std::size_t i = events; i < in.events.size(); ++i) {
            if (in.events[i].kind == api::EventKind::PluginFault) return true;
        }
        return false;
    }));
    const api::TrackSnapshot t = real.state().track(0);
    CHECK(t.inserts[0].faulted() && (t.inserts[0].flags & api::kInsertActive) != 0);
    CHECK((t.inserts[0].flags & api::kInsertBypassed) != 0);
    CHECK((t.inserts[0].flags & api::kInsertRunning) == 0);
    CHECK(t.inserts[4].faulted() && (t.inserts[4].flags & api::kInsertActive) == 0);
    std::size_t faults = 0;
    for (std::size_t i = events; i < in.events.size(); ++i) {
        if (in.events[i].kind != api::EventKind::PluginFault) continue;
        ++faults;
        CHECK(in.events[i].insert == active && in.events[i].track == -1);
        CHECK(in.events[i].text.find("x42-dpl (") != std::string::npos &&
              in.events[i].text.find("slot A) is not running") != std::string::npos);
    }
    CHECK(faults == 1);
    // No host, so no editor: refused with the reason (ADR-0088), never a
    // blank window.
    CHECK(reply_to(real.send(api::to_request(api::OpenPluginEditor{{0, 0}})), r));
    CHECK(r.result == DispatchResult::Failed && r.message.find("not hosting plug-ins") != std::string::npos);

    // Opened again and again, the session's fault stands once: neither the
    // last session's nor a copy per open is replayed to a later client, and
    // none takes a device notice's place (rt-engineer review of #46).
    for (int i = 0; i < 40; ++i) {
        CHECK(reply_to(real.submit(m), r) && r.result == DispatchResult::Ok);
    }
    std::vector<api::EngineEvent> late = late_greeting(real, in);
    CHECK(plugin_faults_in(late) == 1);
    for (const auto& e : late) {
        if (e.kind == api::EventKind::PluginFault) CHECK(e.insert == active && !e.text.empty());
    }

    // Edits that start no host apply: the insert goes out of the chain, and
    // its fault is cleared, for this client and for a later one.
    m.action = api::ModelAction::Apply;
    CHECK(model::encode_operation(model::SetInsertActive{active, false}, m.op, error));
    CHECK(reply_to(real.submit(m), r) && r.result == DispatchResult::Ok);
    CHECK(until(real, in, [&]() {
        return (real.state().track(0).inserts[0].flags & api::kInsertActive) == 0;
    }));
    CHECK(until(real, in, [&]() {
        if (in.events.empty()) return false;
        const api::EngineEvent& e = in.events.back();
        return e.kind == api::EventKind::PluginFault && e.insert == active && e.text.empty();
    }));
    late = late_greeting(real, in);
    CHECK(plugin_faults_in(late) == 0);
    // FlushPluginState: nothing runs, so nothing to record, and Ok.
    api::ModelRequest flush;
    flush.action = api::ModelAction::FlushPluginState;
    flush.op = std::to_string(active);
    CHECK(reply_to(real.submit(flush), r) && r.result == DispatchResult::Ok);

    // A fader ride survives a change to an insert's values: only the
    // faders' part of the mix goes to the Track atomics.
    api::ParameterChange ride;
    ride.track = 0;
    ride.value = 0.5f;
    CHECK(reply_to(real.send(ride), r) && r.result == DispatchResult::Ok);
    CHECK(model::encode_operation(model::SetInsertBypass{inactive, true}, m.op, error));
    CHECK(reply_to(real.submit(m), r) && r.result == DispatchResult::Ok);
    CHECK(until(real, in, [&]() {
        return (real.state().track(0).inserts[4].flags & api::kInsertBypassed) != 0;
    }));
    CHECK(real.state().track(0).gain == 0.5f);
}

// A ride the link lost mid-gesture stays in the Track atomic, a value the
// document does not hold. A Resync applies the document's mix (ADR-0009 §4
// item 3), and so does the rider leaving, for the tracks it rode; another
// client attaching mid-ride leaves the ride alone.
void resync_applies_the_mix() {
    RealEngine real(fresh_dir("resync"), {});
    std::string error;
    CHECK(real.connect(error));
    api::Inbox in;
    const auto answered = [&](uint64_t seq) {
        return until(real, in, [&]() {
            for (const auto& r : in.replies) {
                if (r.seq == seq) return r.result == DispatchResult::Ok;
            }
            return false;
        });
    };
    const auto gain_is = [&](float g) {
        return until(real, in, [&]() { return real.state().track(0).gain == g; });
    };
    api::ParameterChange ride;
    ride.track = 0;
    ride.value = 0.5f;
    CHECK(answered(real.send(ride)));
    CHECK(gain_is(0.5f));
    api::ModelRequest resync;
    resync.action = api::ModelAction::Resync;
    CHECK(answered(real.submit(resync)));
    CHECK(gain_is(1.0f));

    // Everything delivered so far handled, and a publish begun and ended
    // since: what the block says is the server's state after it.
    const auto settled = [&]() {
        api::CommandRequest probe;
        probe.command = "no.such.command";
        const uint64_t seq = real.send(probe);
        const bool got = until(real, in, [&]() {
            for (const auto& r : in.replies) {
                if (r.seq == seq) return true;
            }
            return false;
        });
        const uint64_t hb = real.state().transport().heartbeat;
        return got && until(real, in, [&]() {
                   return real.state().transport().heartbeat >= hb + 2;
               });
    };

    // Another interface attaching mid-ride does not snap the ride back,
    // nor does its leaving: it never rode (review of PR #71).
    ride.value = 0.25f;
    CHECK(answered(real.send(ride)));
    CHECK(gain_is(0.25f));
    late_greeting(real, in);
    CHECK(settled());
    CHECK(real.state().track(0).gain == 0.25f);

    // The rider leaving mid-ride ends its ride: the document's gain is put
    // back. Here a second client rides track 1 and goes with no release.
    EngineControlServer& server = real.engine().server();
    const auto rider = server.attach([](EngineControlServer::Frame) {}, {});
    api::ParameterChange stranded;
    stranded.seq = 1;
    stranded.track = 1;
    stranded.value = 0.75f;
    std::string bytes;
    api::wire::encode(stranded, bytes);
    std::vector<std::string> frames;
    CHECK(api::wire::split_frames(bytes, frames, error));
    for (std::string& f : frames) server.deliver(rider, std::move(f));
    CHECK(until(real, in, [&]() { return real.state().track(1).gain == 0.75f; }));
    server.detach(rider);
    CHECK(until(real, in, [&]() { return real.state().track(1).gain == 1.0f; }));
    // Only the tracks it rode: track 0's ride, the first client's, stays.
    CHECK(settled());
    CHECK(real.state().track(0).gain == 0.25f);
}

// #178 review: a client that leaves with a fader and a pan touched and never
// released frees them, or the track would stay off its lanes for good. Only
// the tracks it touched: another client's touch stays held.
void a_client_leaving_releases_its_touches() {
    RealEngine real(fresh_dir("touch_leave"), {});
    std::string error;
    CHECK(real.connect(error));
    api::Inbox in;
    const auto answered = [&](uint64_t seq) {
        return until(real, in, [&]() {
            for (const auto& r : in.replies) {
                if (r.seq == seq) return r.result == DispatchResult::Ok;
            }
            return false;
        });
    };
    CHECK(until(real, in, [&]() { return !in.model.empty(); }));
    api::ParameterChange mine;
    mine.track = 0;
    mine.value = 0.5f;
    mine.gesture = api::Gesture::Touch;
    CHECK(answered(real.send(mine)));

    EngineControlServer& server = real.engine().server();
    const auto rider = server.attach([](EngineControlServer::Frame) {}, {});
    const auto deliver = [&](const api::ParameterChange& c) {
        std::string bytes;
        api::wire::encode(c, bytes);
        std::vector<std::string> frames;
        CHECK(api::wire::split_frames(bytes, frames, error));
        for (std::string& f : frames) server.deliver(rider, std::move(f));
    };
    api::ParameterChange theirs;
    theirs.seq = 1;
    theirs.track = 1;
    theirs.value = 0.75f;
    theirs.gesture = api::Gesture::Touch;
    deliver(theirs);
    theirs.seq = 2;
    theirs.param = api::ParamId::Pan;
    theirs.value = -0.5f;
    deliver(theirs);
    const uint8_t both = (1u << kAutoVolume) | (1u << kAutoPan);
    CHECK(until(real, in, [&]() { return real.session().tracks()[1]->touched() == both; }));
    server.detach(rider);
    CHECK(until(real, in, [&]() { return real.session().tracks()[1]->touched() == 0; }));
    CHECK(real.session().tracks()[0]->touched() == 1u << kAutoVolume);
}

// ADR-0022 update of 2026-10-31 on the real engine: a send's level and an
// aux's gain ridden as ParameterChanges reach the session's atomics with no
// model update; an unrelated edit leaves the ride, the release's SetSendMix
// applies, and a rider that leaves has the document's value put back on
// what it rode, and only that.
void live_send_and_aux_rides() {
    RealEngine real(fresh_dir("live_send_rides"), {});
    std::string error;
    CHECK(real.connect(error));
    api::Inbox in;
    model::Replica replica;
    std::size_t fed = 0;
    const auto feed = [&]() {
        for (; fed < in.model.size(); ++fed) {
            std::string why;
            CHECK(replica.receive(from_wire(in.model[fed]), why));
        }
    };
    const auto reply_to = [&](uint64_t seq, api::CommandReply& out) {
        const bool got = until(real, in, [&]() {
            for (const auto& r : in.replies) {
                if (r.seq == seq) {
                    out = r;
                    return true;
                }
            }
            return false;
        });
        feed();
        return got;
    };
    const auto apply = [&](const model::Operation& op, api::CommandReply& r) {
        api::ModelRequest m;
        m.action = api::ModelAction::Apply;
        std::string why;
        return model::encode_operation(op, m.op, why) && reply_to(real.submit(m), r) &&
               r.result == DispatchResult::Ok;
    };
    CHECK(until(real, in, [&]() { return !in.model.empty(); }));
    feed();
    CHECK(replica.synced());
    if (!replica.synced()) return;
    model::Id next = replica.current().next_id;
    const model::Id verb = next++;
    const model::Id room = next++;
    api::CommandReply r;
    const uint64_t revision_before_edits = replica.current().revision;
    CHECK(apply(model::AddBus{verb, "Verb", model::BusMix{}}, r));
    CHECK(apply(model::AddBus{room, "Room", model::BusMix{}}, r));
    model::AddSend send;
    send.strip = replica.current().edit->tracks[0]->id;
    send.send = next++;
    send.slot = 2;
    send.bus = verb;
    send.mix.level_db = 0.0f;
    CHECK(apply(send, r));
    // A bus's own send: strip tracks + 0, slot 0.
    model::AddSend chain;
    chain.strip = verb;
    chain.send = next++;
    chain.bus = room;
    chain.mix.level_db = 0.0f;
    CHECK(apply(chain, r));
    Session& session = real.session();
    const auto tracks = static_cast<uint32_t>(session.tracks().size());
    CHECK(until(real, in, [&]() {
        return session.send_level(0, 2) == 1.0f && session.send_level(tracks, 0) == 1.0f;
    }));
    // The session's atomics follow the apply before its model update has been
    // broadcast, so the four edits' updates can still be in flight here. Wait
    // for the replica to hold all four (one revision each) before taking the
    // baseline, or a late one is counted as the ride's.
    CHECK(until(real, in, [&]() {
        feed();
        return replica.current().revision >= revision_before_edits + 4;
    }));
    const uint64_t revision = replica.current().revision;
    const std::size_t updates = in.model.size();

    api::ParameterChange ride;
    ride.param = api::ParamId::SendLevel;
    ride.id = send.send;
    ride.value = 0.5f;
    ride.gesture = api::Gesture::Touch;
    CHECK(reply_to(real.send(ride), r) && r.result == DispatchResult::Ok);
    CHECK(session.send_level(0, 2) == 0.5f);
    ride.id = chain.send;
    ride.value = 0.75f;
    ride.gesture = api::Gesture::Move;
    CHECK(reply_to(real.send(ride), r) && r.result == DispatchResult::Ok);
    CHECK(session.send_level(tracks, 0) == 0.75f);
    ride.param = api::ParamId::AuxGain;
    ride.id = room;
    ride.value = 2.0f;
    CHECK(reply_to(real.send(ride), r) && r.result == DispatchResult::Ok);
    CHECK(session.aux_gain(1) == 2.0f);
    // The rest of the send's state is the document's: a ride moves the level
    // alone, and none of it is a revision.
    CHECK(in.model.size() == updates && replica.current().revision == revision);

    // An unrelated edit leaves the rides where they are.
    model::AddMarker marker;
    marker.marker.id = next++;
    marker.marker.name = "Ride";
    CHECK(apply(marker, r));
    CHECK(session.send_level(0, 2) == 0.5f && session.aux_gain(1) == 2.0f);

    // The release's SetSendMix is what is saved, and the atomics follow it.
    model::SendMix saved = *replica.current().mix.find_send(send.send);
    saved.level_db = -12.0f;
    CHECK(apply(model::SetSendMix{saved}, r));
    CHECK(std::fabs(session.send_level(0, 2) - std::pow(10.0f, -12.0f / 20.0f)) < 1e-6f);

    // A second client rides the track's send and the Verb's return, then
    // leaves with no release: both go back to the document's, and the
    // first client's ride on Room's gain stays.
    ride.param = api::ParamId::AuxGain;
    ride.id = room;
    ride.value = 2.0f;
    CHECK(reply_to(real.send(ride), r) && r.result == DispatchResult::Ok);
    EngineControlServer& server = real.engine().server();
    const auto rider = server.attach([](EngineControlServer::Frame) {}, {});
    const auto deliver = [&](const api::ParameterChange& c) {
        std::string bytes;
        api::wire::encode(c, bytes);
        std::vector<std::string> frames;
        CHECK(api::wire::split_frames(bytes, frames, error));
        for (std::string& f : frames) server.deliver(rider, std::move(f));
    };
    api::ParameterChange stranded;
    stranded.seq = 1;
    stranded.param = api::ParamId::SendLevel;
    stranded.id = send.send;
    stranded.value = 3.0f;
    deliver(stranded);
    stranded.seq = 2;
    stranded.param = api::ParamId::AuxGain;
    stranded.id = verb;
    stranded.value = 0.125f;
    deliver(stranded);
    CHECK(until(real, in, [&]() {
        return session.send_level(0, 2) == 3.0f && session.aux_gain(0) == 0.125f;
    }));
    server.detach(rider);
    CHECK(until(real, in, [&]() {
        return std::fabs(session.send_level(0, 2) - std::pow(10.0f, -12.0f / 20.0f)) < 1e-6f &&
               session.aux_gain(0) == 1.0f;
    }));
    CHECK(session.aux_gain(1) == 2.0f);

    // Refused by name: an id with no send, a NaN.
    ride.param = api::ParamId::SendLevel;
    ride.id = verb;
    CHECK(reply_to(real.send(ride), r) && r.result == DispatchResult::Failed);
    CHECK(r.message == "there is no send " + std::to_string(verb));
    ride.id = send.send;
    ride.value = std::numeric_limits<float>::quiet_NaN();
    CHECK(reply_to(real.send(ride), r) && r.result == DispatchResult::Failed);
    CHECK(r.message == "send level must be from 0 to 4 (linear)");
}

}  // namespace

// ADR-0015 §5 on the real engine: Options::midi_max_entries is the budget,
// a session over it is refused at open by name, whole, and one at 90 % of
// it opens with a Notice, so the operator hears of it before a take.
void midi_budget_at_open_and_its_notice() {
    EngineControlServer::Options opts;
    opts.midi_max_entries = 10;
    RealEngine real(fresh_dir("midi_budget"), opts);
    std::string error;
    CHECK(real.connect(error));
    api::Inbox in;
    // One MIDI track whose one region holds `n` controller events, as the
    // interface sends a session: a bundle with its sequence file.
    const auto bundle = [&](int n) {
        model::SessionSettings settings;
        settings.name = "Budget";
        model::History h(model::new_session(settings));
        model::AddTrack t;
        t.track = 1;
        t.playlist = 2;
        t.name = "Bass";
        t.playlist_name = "Bass.01";
        t.kind = model::TrackKind::Midi;
        t.channels = 0;
        model::MidiLists seq;
        for (int i = 0; i < n; ++i) seq.events.push_back(model::MidiEvent{i, 0xB0, 1, 2});
        model::MidiRegion r;
        r.id = 3;
        r.name = "Bass_01";
        r.length = model::kTicksPerQuarter;
        r.data = std::make_shared<const model::MidiSequence>(seq);
        std::string out, why;
        CHECK(h.apply(t, why) && h.apply(model::PlaceMidiRegion{2, r, 0, {}}, why));
        CHECK(model::encode_session_bundle(h.current(), model::WriteInfo{"test", 1}, out, why));
        return out;
    };
    const auto load = [&](int n, api::CommandReply& out) {
        api::ModelRequest m;
        m.action = api::ModelAction::Load;
        m.op = api::wire::encode_load("", bundle(n));
        const uint64_t seq = real.submit(m);
        return until(real, in, [&]() {
            for (const auto& r : in.replies) {
                if (r.seq != seq) continue;
                out = r;
                return true;
            }
            return false;
        });
    };
    api::CommandReply r;
    CHECK(load(11, r) && r.result == DispatchResult::Failed);
    CHECK(r.message.find("holds 11 MIDI notes and events") != std::string::npos);
    CHECK(r.message.find("midi_max_entries of 10; raise the setting") != std::string::npos);
    CHECK(load(9, r) && r.result == DispatchResult::Ok);
    CHECK(until(real, in, [&]() {
        for (const auto& e : in.events) {
            if (e.kind == api::EventKind::Notice &&
                e.text.find("MIDI holds 9 of the 10 notes and events") != std::string::npos) {
                return true;
            }
        }
        return false;
    }));
}

bool wait_for(const std::function<bool()>& pred) {
    for (int i = 0; i < 2000 && !pred(); ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    return pred();
}

// Opens a session with MIDI, so its Snapshot has a chunk table, and waits
// for the first client to have that Snapshot: the Load's reply goes out
// before the worker encodes it, so only its arrival says it was encoded.
// The connect's own Snapshot is waited for first, so it is not taken for
// the Load's.
bool load_midi_session(RealEngine& real, api::Inbox& in) {
    const auto snapshot_from = [&](std::size_t from) {
        for (std::size_t i = from; i < in.model.size(); ++i) {
            if (in.model[i].kind == api::ModelUpdateKind::Snapshot) return true;
        }
        return false;
    };
    if (!until(real, in, [&]() { return snapshot_from(0); })) return false;
    std::string error;
    model::SessionSettings settings;
    settings.name = "Parts";
    model::History h(model::new_session(settings));
    model::AddTrack t;
    t.track = 1;
    t.playlist = 2;
    t.name = "Keys";
    t.playlist_name = "Keys.01";
    t.kind = model::TrackKind::Midi;
    t.channels = 0;
    model::MidiLists seq;
    for (int i = 0; i < 2000; ++i) seq.events.push_back(model::MidiEvent{i * 9600, 0xB0, 1, 2});
    model::MidiRegion r;
    r.id = 3;
    r.name = "Keys_01";
    r.length = 16 * model::kTicksPerQuarter;
    r.data = std::make_shared<const model::MidiSequence>(seq);
    if (!h.apply(t, error) || !h.apply(model::PlaceMidiRegion{2, r, 0, {}}, error)) return false;
    api::ModelRequest load;
    load.action = api::ModelAction::Load;
    if (!model::encode_session_bundle(h.current(), model::WriteInfo{"test", 1}, load.op, error)) {
        return false;
    }
    load.op = api::wire::encode_load("", load.op);
    const std::size_t before = in.model.size();
    real.submit(load);
    return until(real, in, [&]() { return snapshot_from(before); });
}

// A client on a transport that never drains, attached straight to the
// server: what it was sent, decoded, and why it was refused.
struct StuckClient {
    struct Got {
        std::mutex mutex;
        std::vector<std::string> frames;
        std::string refused;
    };
    EngineControlServer& server;
    std::shared_ptr<Got> got = std::make_shared<Got>();
    std::shared_ptr<std::atomic<std::size_t>> queued =
        std::make_shared<std::atomic<std::size_t>>(std::size_t{1} << 30);
    EngineControlServer::ClientId id = 0;

    explicit StuckClient(EngineControlServer& s) : server(s) {
        auto g = got;
        auto q = queued;
        id = server.attach(
            [g](EngineControlServer::Frame frame) {
                std::lock_guard<std::mutex> lock(g->mutex);
                g->frames.push_back(*frame);
            },
            [g](const std::string& why) {
                std::lock_guard<std::mutex> lock(g->mutex);
                g->refused = why;
            },
            [q]() { return q->load(); });
    }
    api::Inbox inbox() const {
        std::lock_guard<std::mutex> lock(got->mutex);
        api::wire::Reassembler reassembler;
        api::Inbox in;
        std::string message, why;
        for (const std::string& f : got->frames) {
            if (reassembler.add(f, message, why) == api::wire::Reassembler::Result::Complete) {
                api::wire::decode_into(message, in, why);
            }
        }
        return in;
    }
    std::vector<api::ModelUpdateKind> kinds() const {
        std::vector<api::ModelUpdateKind> out;
        for (const api::ModelUpdate& m : inbox().model) out.push_back(m.kind);
        return out;
    }
    std::string refused() const {
        std::lock_guard<std::mutex> lock(got->mutex);
        return got->refused;
    }
    void send(const api::ModelRequest& m) const {
        std::string bytes, error;
        api::wire::encode(m, bytes);
        std::vector<std::string> frames;
        api::wire::split_frames(bytes, frames, error);
        for (std::string& f : frames) server.deliver(id, std::move(f));
    }
};

std::size_t count(const std::vector<api::ModelUpdateKind>& kinds, api::ModelUpdateKind k) {
    return static_cast<std::size_t>(std::count(kinds.begin(), kinds.end(), k));
}

// ADR-0015 §4: a Snapshot is encoded on the server's worker, and its parts
// go out as the client's transport drains them. A client whose transport is
// full gets its header and waits; an edit meanwhile reaches every other
// client at once and this one only after its window, never inside it.
void snapshot_parts_are_paced_and_held() {
    RealEngine real(fresh_dir("parts"), {});
    std::string error;
    CHECK(real.connect(error));
    api::Inbox in;
    CHECK(load_midi_session(real, in));
    EngineControlServer& server = real.engine().server();
    const uint64_t encoded = server.snapshots_encoded();

    StuckClient stuck(server);
    CHECK(wait_for([&]() { return stuck.kinds().size() == 1; }));
    CHECK(stuck.kinds().front() == api::ModelUpdateKind::SnapshotHeader);
    CHECK(server.snapshots_encoded() == encoded + 1);
    // An edit while the attaching client waits: the first client has it.
    model::AddMarker add;
    add.marker.id = 100;
    add.marker.name = "During";
    api::ModelRequest m;
    CHECK(model::encode_operation(add, m.op, error));
    const std::size_t before = in.model.size();
    real.submit(m);
    CHECK(until(real, in, [&]() { return in.model.size() > before; }));
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
    CHECK(stuck.kinds().size() == 1);
    // The transport drains: the part, the window, then the edit.
    stuck.queued->store(0);
    CHECK(wait_for([&]() { return stuck.kinds().size() == 4; }));
    const std::vector<api::ModelUpdateKind> k = stuck.kinds();
    CHECK(k.size() == 4 && k[1] == api::ModelUpdateKind::SnapshotPart &&
          k[2] == api::ModelUpdateKind::Snapshot && k[3] == api::ModelUpdateKind::Op);
    server.detach(stuck.id);
    std::printf("  the document thread held %llu us at most to take a Snapshot's copy\n",
                static_cast<unsigned long long>(server.longest_snapshot_copy_us()));
}

// Review of #120: a client that stops reading after its Snapshot's header
// used to hold every later broadcast without bound, since its transport
// never filled. Past max_held_bytes it is refused by name, as the socket
// refuses one it cannot queue for, and the other clients go on.
void what_waits_behind_a_snapshot_is_bounded() {
    EngineControlServer::Options opts;
    opts.max_held_bytes = 64 << 10;
    RealEngine real(fresh_dir("held"), opts);
    std::string error;
    CHECK(real.connect(error));
    api::Inbox in;
    CHECK(load_midi_session(real, in));
    EngineControlServer& server = real.engine().server();
    StuckClient stuck(server);
    CHECK(wait_for([&]() { return stuck.kinds().size() == 1; }));
    const uint64_t refused = server.refused();
    const std::size_t before = in.model.size();
    constexpr int kEdits = 100;
    for (int i = 0; i < kEdits; ++i) {
        model::AddMarker add;
        add.marker.id = 100 + static_cast<model::Id>(i);
        add.marker.position = 48000 * i;
        add.marker.name = std::string(1000, 'x');
        api::ModelRequest m;
        CHECK(model::encode_operation(add, m.op, error));
        real.submit(m);
    }
    CHECK(until(real, in, [&]() { return in.model.size() >= before + kEdits; }));
    CHECK(wait_for([&]() { return !stuck.refused().empty(); }));
    CHECK(stuck.refused().find("stopped reading while its Snapshot was sent") !=
          std::string::npos);
    CHECK(server.refused() == refused + 1);
    CHECK(stuck.kinds().size() == 1);
}

// Review of #120: Resyncs from a client that has not been sent its Snapshot
// share one encoded window instead of each holding one. The first one comes
// while that client's Snapshot is part-sent, so it gets that Snapshot
// again; every one after it is answered by the one already waiting.
void resyncs_share_one_snapshot() {
    RealEngine real(fresh_dir("resyncs"), {});
    std::string error;
    CHECK(real.connect(error));
    api::Inbox in;
    CHECK(load_midi_session(real, in));
    EngineControlServer& server = real.engine().server();
    StuckClient stuck(server);
    CHECK(wait_for([&]() { return stuck.kinds().size() == 1; }));
    const uint64_t encoded = server.snapshots_encoded();
    const uint64_t asked = server.snapshots_asked();
    constexpr int kResyncs = 5;
    for (int i = 0; i < kResyncs; ++i) {
        api::ModelRequest m;
        m.seq = 1000 + static_cast<uint64_t>(i);
        m.action = api::ModelAction::Resync;
        stuck.send(m);
    }
    // Every one handled while the transport is still full.
    CHECK(wait_for([&]() { return server.snapshots_asked() == asked + kResyncs; }));
    CHECK(server.snapshots_encoded() == encoded);
    stuck.queued->store(0);
    CHECK(wait_for([&]() { return stuck.inbox().replies.size() == kResyncs; }));
    const api::Inbox got = stuck.inbox();
    for (const api::CommandReply& r : got.replies) CHECK(r.result == DispatchResult::Ok);
    CHECK(server.snapshots_encoded() == encoded);
    CHECK(count(stuck.kinds(), api::ModelUpdateKind::Snapshot) == 2);
    model::Replica replica;
    std::string why;
    bool fed = true;
    for (const api::ModelUpdate& u : got.model) fed = replica.receive(from_wire(u), why) && fed;
    CHECK(fed && replica.synced());
    server.detach(stuck.id);
}

// Review of #120 (architect): a sequence file over one part, which a real
// session within the budget can hold, opens in parts rather than refused.
void a_sequence_over_a_part_opens_in_parts() {
    RealEngine real(fresh_dir("big_load"), {});
    std::string error;
    CHECK(real.connect(error));
    api::Inbox in;
    CHECK(until(real, in, [&]() { return !in.model.empty(); }));
    model::SessionSettings settings;
    settings.name = "Big";
    model::History h(model::new_session(settings));
    model::AddTrack t;
    t.track = 1;
    t.playlist = 2;
    t.name = "Synth";
    t.playlist_name = "Synth.01";
    t.kind = model::TrackKind::Midi;
    t.channels = 0;
    model::MidiLists seq;
    std::vector<uint8_t> message(model::kMaxSysexBytes, 0x11);
    message.front() = 0xF0;
    message.back() = 0xF7;
    // Four a chunk: about 18 MiB in one sequence file.
    for (int i = 0; i < 4400; ++i) {
        seq.sysex.push_back(model::MidiSysEx{i * model::kTicksPerQuarter, message});
    }
    model::MidiRegion r;
    r.id = 3;
    r.name = "Synth_01";
    r.length = 16 * model::kTicksPerQuarter;
    r.data = std::make_shared<const model::MidiSequence>(seq);
    CHECK(h.apply(t, error) && h.apply(model::PlaceMidiRegion{2, r, 0, {}}, error));
    std::string load;
    std::vector<std::string> parts;
    CHECK(model::encode_load_parts(h.current(), model::WriteInfo{"test", 1}, load, parts, error,
                                   nullptr, api::wire::kMaxPartBytes));
    CHECK(model::encode_sequence(*r.data).size() > std::size_t{17} << 20 && parts.size() >= 2);
    // Longer than until(): 18 MiB is encoded and decoded on the way.
    const auto polled = [&](const std::function<bool()>& pred) {
        return wait_for([&]() {
            real.poll(in);
            return pred();
        });
    };
    const auto answer = [&](uint64_t seq_no, api::CommandReply& out) {
        return polled([&]() {
            for (const auto& x : in.replies) {
                if (x.seq != seq_no) continue;
                out = x;
                return true;
            }
            return false;
        });
    };
    api::CommandReply reply;
    for (std::string& p : parts) {
        api::ModelRequest m;
        m.action = api::ModelAction::LoadPart;
        m.op = std::move(p);
        CHECK(answer(real.submit(m), reply) && reply.result == DispatchResult::Ok);
    }
    const std::size_t before = in.model.size();
    api::ModelRequest m;
    m.action = api::ModelAction::Load;
    m.op = api::wire::encode_load("", load);
    CHECK(answer(real.submit(m), reply) && reply.result == DispatchResult::Ok);
    model::Replica replica;
    CHECK(polled([&]() {
        return in.model.size() > before && in.model.back().kind == api::ModelUpdateKind::Snapshot;
    }));
    std::string why;
    bool fed = true;
    for (std::size_t i = before; i < in.model.size(); ++i) {
        fed = replica.receive(from_wire(in.model[i]), why) && fed;
    }
    CHECK(fed && replica.synced() &&
          replica.current().edit->tracks[0]->midi_playlists[0]->regions[0].data->lists() ==
              r.data->lists());
}

// ADR-0018 §2, §4 on the real engine: the folder stands from the start, as
// an absolute path, and a client that attaches later is sent the one that
// stands now. A file opened from "Session File Backups/" is of the folder
// above it. A folder another engine holds refuses the Load, and the
// session, its document and its folder stay.
void the_session_folder_follows_the_load() {
    const fs::path dir = fresh_dir("folder");
    const fs::path other = fresh_dir("folder_other");
    const fs::path busy = fresh_dir("folder_busy");
    struct Gone {
        std::vector<fs::path> paths;
        ~Gone() {
            std::error_code ec;
            for (const fs::path& p : paths) fs::remove_all(p, ec);
        }
    } gone{{other, busy}};
    EngineControlServer::Options opts;
    const model::Snapshot start = RealEngine::start_document(dir);
    opts.initial_document = std::make_shared<model::Snapshot>(start);
    RealEngine real(dir, opts);
    std::string error;
    CHECK(real.connect(error));
    api::Inbox in;
    const auto replied = [&](uint64_t seq, DispatchResult want, std::string* message = nullptr) {
        return until(real, in, [&]() {
            for (const auto& r : in.replies) {
                if (r.seq != seq) continue;
                if (message != nullptr) *message = r.message;
                return r.result == want;
            }
            return false;
        });
    };
    const auto folder = [](const api::Inbox& from) -> const api::EngineEvent* {
        for (auto it = from.events.rbegin(); it != from.events.rend(); ++it) {
            if (it->kind == api::EventKind::SessionFolder) return &*it;
        }
        return nullptr;
    };
    const std::string at_start = fs::absolute(dir).lexically_normal().string();
    CHECK(until(real, in, [&]() { return folder(in) != nullptr; }));
    CHECK(folder(in)->text == at_start);
    CHECK((folder(in)->flags & api::kFolderUntitled) == 0);

    std::string bytes;
    CHECK(model::serialize(start, model::WriteInfo{"test", 1}, bytes, error));
    const auto write = [&](const fs::path& file) {
        std::error_code ec;
        fs::create_directories(file.parent_path(), ec);
        std::FILE* f = std::fopen(file.string().c_str(), "wb");
        if (f == nullptr) return false;
        const bool ok = std::fwrite(bytes.data(), 1, bytes.size(), f) == bytes.size();
        return std::fclose(f) == 0 && ok;
    };
    const fs::path backup = other / "Session File Backups" / "Song.v3.sonora";
    CHECK(write(backup));
    api::ModelRequest load;
    load.action = api::ModelAction::Load;
    load.op = api::wire::encode_load(backup.string(), bytes);
    const std::size_t before_load = in.model.size();
    CHECK(replied(real.submit(load), DispatchResult::Ok));
    const std::string opened = other.lexically_normal().string();
    CHECK(until(real, in, [&]() { return folder(in) != nullptr && folder(in)->text == opened; }));
    // The Load's Snapshot, encoded on the worker, is in before anything is
    // counted below.
    CHECK(until(real, in, [&]() {
        for (std::size_t i = before_load; i < in.model.size(); ++i) {
            if (in.model[i].kind == api::ModelUpdateKind::Snapshot) return true;
        }
        return false;
    }));
    CHECK(fs::is_directory(other / "Audio Files"));
    CHECK(!fs::exists(other / "Session File Backups" / "Audio Files"));

    // Late: the folder that stands now, not the one at start.
    StuckClient late(real.engine().server());
    late.queued->store(0);
    CHECK(wait_for([&]() {
        const api::Inbox got = late.inbox();
        return folder(got) != nullptr && folder(got)->text == opened;
    }));

    // Another engine holds this one: refused, nothing moves.
    CHECK(write(busy / "Busy.sonora"));
    platform::FolderLock theirs;
    CHECK(theirs.acquire(busy.string(), error) == platform::FolderLock::Result::Held);
    const std::size_t updates = in.model.size();
    const std::size_t announced = std::count_if(in.events.begin(), in.events.end(), [](const auto& e) {
        return e.kind == api::EventKind::SessionFolder;
    });
    load.op = api::wire::encode_load((busy / "Busy.sonora").string(), bytes);
    std::string message;
    CHECK(replied(real.submit(load), DispatchResult::Failed, &message));
    CHECK(message.find("the session's folder could not be opened") != std::string::npos);
    CHECK(message.find("Stop the other engine first") != std::string::npos);
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    real.poll(in);
    CHECK(in.model.size() == updates);
    CHECK(std::count_if(in.events.begin(), in.events.end(), [](const auto& e) {
              return e.kind == api::EventKind::SessionFolder;
          }) == static_cast<std::ptrdiff_t>(announced));
    CHECK(*real.session().folder() == opened);
}

// The folder a slow save writes, and whether its lock was free while it
// did: Options::save_sync_directory, called on the saver's thread.
std::mutex slow_save_mutex;
std::string slow_save_folder;
std::atomic<int> slow_save_syncs{0};
std::atomic<bool> slow_save_unlocked{false};

bool slow_save_sync(const std::string&) {
    if (slow_save_syncs.fetch_add(1) == 0) std::this_thread::sleep_for(std::chrono::milliseconds(300));
    std::lock_guard<std::mutex> lock(slow_save_mutex);
    platform::FolderLock probe;
    std::string error;
    if (probe.acquire(slow_save_folder, error) == platform::FolderLock::Result::Held) {
        slow_save_unlocked.store(true);
    }
    return true;
}

// PR #142 review N3: a Load did not wait for the saver. A Save sent before
// it was still writing the old folder after the Load had let go of its
// lock, so another engine could have taken the folder in the meantime; and
// the Save's reply came after the Load's.
void a_load_waits_for_the_save_before_it() {
    const fs::path dir = fresh_dir("fence");
    const fs::path first = fresh_dir("fence_first");
    const fs::path second = fresh_dir("fence_second");
    struct Gone {
        std::vector<fs::path> paths;
        ~Gone() {
            std::error_code ec;
            for (const fs::path& p : paths) fs::remove_all(p, ec);
        }
    } gone{{first, second}};
    EngineControlServer::Options opts;
    const model::Snapshot start = RealEngine::start_document(dir);
    opts.initial_document = std::make_shared<model::Snapshot>(start);
    opts.save_sync_directory = slow_save_sync;
    RealEngine real(dir, opts);
    std::string error;
    CHECK(real.connect(error));
    api::Inbox in;
    const auto reply_at = [&](uint64_t seq) -> std::ptrdiff_t {
        for (std::size_t i = 0; i < in.replies.size(); ++i) {
            if (in.replies[i].seq == seq) return static_cast<std::ptrdiff_t>(i);
        }
        return -1;
    };
    std::string bytes;
    CHECK(model::serialize(start, model::WriteInfo{"test", 1}, bytes, error));
    const auto write = [&](const fs::path& file) {
        std::error_code ec;
        fs::create_directories(file.parent_path(), ec);
        std::FILE* f = std::fopen(file.string().c_str(), "wb");
        if (f == nullptr) return false;
        const bool ok = std::fwrite(bytes.data(), 1, bytes.size(), f) == bytes.size();
        return std::fclose(f) == 0 && ok;
    };
    const fs::path first_file = first / "First.sonora";
    CHECK(write(first_file));
    CHECK(write(second / "Second.sonora"));
    api::ModelRequest load;
    load.action = api::ModelAction::Load;
    load.op = api::wire::encode_load(first_file.string(), bytes);
    const uint64_t opened = real.submit(load);
    CHECK(until(real, in, [&]() { return reply_at(opened) >= 0; }));
    CHECK(in.replies[static_cast<std::size_t>(reply_at(opened))].result == DispatchResult::Ok);

    {
        std::lock_guard<std::mutex> lock(slow_save_mutex);
        slow_save_folder = first.lexically_normal().string();
    }
    api::ModelRequest save;
    save.action = api::ModelAction::Save;
    save.op = api::wire::encode_save(first_file.string(), bytes);
    const uint64_t saved = real.submit(save);
    load.op = api::wire::encode_load((second / "Second.sonora").string(), bytes);
    const uint64_t moved = real.submit(load);
    CHECK(until(real, in, [&]() { return reply_at(saved) >= 0 && reply_at(moved) >= 0; }));
    CHECK(reply_at(saved) >= 0 &&
          in.replies[static_cast<std::size_t>(reply_at(saved))].result == DispatchResult::Ok);
    CHECK(reply_at(moved) >= 0 &&
          in.replies[static_cast<std::size_t>(reply_at(moved))].result == DispatchResult::Ok);
    CHECK(slow_save_syncs.load() > 0);
    CHECK(!slow_save_unlocked.load());
    CHECK(reply_at(saved) < reply_at(moved));
    CHECK(*real.session().folder() == second.lexically_normal().string());
    // PR #147 review N-A: the control thread waits for the save, so the
    // operator is told why the Load is not answered yet.
    CHECK(std::any_of(in.events.begin(), in.events.end(), [](const api::EngineEvent& e) {
        return e.kind == api::EventKind::Notice &&
               e.text.find("Finishing the save before opening") != std::string::npos;
    }));
}

// The last SessionFolder event `in` holds, or null.
const api::EngineEvent* last_folder(const api::Inbox& in) {
    for (auto it = in.events.rbegin(); it != in.events.rend(); ++it) {
        if (it->kind == api::EventKind::SessionFolder) return &*it;
    }
    return nullptr;
}

bool touch(const fs::path& path) {
    std::FILE* f = std::fopen(path.string().c_str(), "wb");
    if (f == nullptr) return false;
    return std::fclose(f) == 0;
}

// ADR-0018 §3: a Load with an empty path is a new session, and gets a
// folder of its own under the sessions root; until this item it kept the
// folder of the session before it, so two sessions shared one. A fresh
// Untitled folder, with nothing in it yet, is the new session's as it is.
void a_new_session_gets_its_own_untitled_folder() {
    const fs::path root = fresh_dir("untitled_root");
    struct Gone {
        fs::path p;
        ~Gone() {
            std::error_code ec;
            fs::remove_all(p, ec);
        }
    } gone{root};
    const fs::path first = root / "Untitled";
    fs::create_directories(first);
    EngineControlServer::Options opts;
    opts.sessions_root = root.string();
    const model::Snapshot start = RealEngine::start_document(first);
    opts.initial_document = std::make_shared<model::Snapshot>(start);
    RealEngine real(first, opts, false, true);
    std::string error;
    CHECK(real.connect(error));
    api::Inbox in;
    CHECK(until(real, in, [&]() { return last_folder(in) != nullptr; }));
    CHECK(last_folder(in) != nullptr && last_folder(in)->text == first.string() &&
          (last_folder(in)->flags & api::kFolderUntitled) != 0);

    std::string bytes;
    CHECK(model::serialize(start, model::WriteInfo{"test", 1}, bytes, error));
    api::ModelRequest load;
    load.action = api::ModelAction::Load;
    load.op = api::wire::encode_load("", bytes);
    const auto loaded = [&](uint64_t seq) {
        return until(real, in, [&]() {
            return std::any_of(in.replies.begin(), in.replies.end(), [&](const api::CommandReply& r) {
                return r.seq == seq && r.result == DispatchResult::Ok;
            });
        });
    };
    // Nothing is in it yet: the new session takes it.
    CHECK(loaded(real.submit(load)));
    CHECK(*real.session().folder() == first.string());
    CHECK(!fs::exists(root / "Untitled 2"));

    CHECK(touch(first / "Audio Files" / "notes.txt"));
    CHECK(loaded(real.submit(load)));
    const std::string second = (root / "Untitled 2").string();
    CHECK(until(real, in, [&]() { return last_folder(in) != nullptr && last_folder(in)->text == second; }));
    CHECK(last_folder(in) != nullptr && (last_folder(in)->flags & api::kFolderUntitled) != 0);
    CHECK(*real.session().folder() == second);
    CHECK(fs::exists(first / "Audio Files" / "notes.txt"));
}

// ADR-0030 section 3, protocol 54: a Load whose path carries the template
// prefix opens the template as a new session in a fresh Untitled folder with
// the template's plugin states copied in. The template's folder is only
// read: an autosave, a take or a Save As that fails cannot write into it.
void a_template_opens_in_a_new_untitled_folder() {
    const fs::path root = fresh_dir("template_load_root");
    struct Gone {
        fs::path p;
        ~Gone() {
            std::error_code ec;
            fs::remove_all(p, ec);
        }
    } gone{root};
    const fs::path first = root / "Untitled";
    fs::create_directories(first);
    const fs::path tdir = root / "Templates" / "Band";
    fs::create_directories(tdir / "Plugin State");
    CHECK(touch(tdir / "Plugin State" / "abc.state"));
    CHECK(touch(tdir / "Band.sonora"));
    EngineControlServer::Options opts;
    opts.sessions_root = (root / "Sessions").string();
    fs::create_directories(opts.sessions_root);
    const model::Snapshot start = RealEngine::start_document(first);
    opts.initial_document = std::make_shared<model::Snapshot>(start);
    RealEngine real(first, opts, false, true);
    std::string error;
    CHECK(real.connect(error));
    api::Inbox in;
    std::string bytes;
    CHECK(model::serialize(start, model::WriteInfo{"test", 1}, bytes, error));
    const auto answer = [&](uint64_t seq) {
        api::CommandReply got;
        until(real, in, [&]() {
            for (const api::CommandReply& r : in.replies)
                if (r.seq == seq) got = r;
            return got.seq == seq;
        });
        return got;
    };
    const auto before = [&]() {
        std::vector<std::string> out;
        for (const auto& e : fs::recursive_directory_iterator(tdir)) out.push_back(e.path().string());
        std::sort(out.begin(), out.end());
        return out;
    };
    const std::vector<std::string> kept = before();

    api::ModelRequest load;
    load.action = api::ModelAction::Load;
    load.op = api::wire::encode_load(std::string(api::kLoadTemplatePrefix) + (tdir / "Band.sonora").string(), bytes);
    const api::CommandReply ok = answer(real.submit(load));
    CHECK(ok.result == DispatchResult::Ok);
    const fs::path in_folder(*real.session().folder());
    CHECK(in_folder != tdir);
    CHECK(in_folder.parent_path() == fs::path(opts.sessions_root));
    CHECK(fs::exists(in_folder / "Plugin State" / "abc.state"));
    CHECK(until(real, in, [&]() { return last_folder(in) != nullptr && last_folder(in)->text == in_folder.string(); }));
    CHECK(last_folder(in) != nullptr && (last_folder(in)->flags & api::kFolderUntitled) != 0);
    CHECK(before() == kept);

    // A path that is no template file is refused and leaves the session.
    api::ModelRequest bad;
    bad.action = api::ModelAction::Load;
    bad.op = api::wire::encode_load(std::string(api::kLoadTemplatePrefix) + (tdir / "Gone.sonora").string(), bytes);
    const api::CommandReply refused = answer(real.submit(bad));
    CHECK(refused.result == DispatchResult::Failed);
    CHECK(refused.message.find("no template session file") != std::string::npos);
    CHECK(fs::path(*real.session().folder()) == in_folder);
    CHECK(before() == kept);
}

// ADR-0018 §3 and PR #142 review N2: the first Save of an untitled session
// renames its folder to the one the interface names, so the takes stay
// beside the session file and a session called "Bass" is saved as Bass,
// not as its folder's "Untitled".
void the_first_save_names_the_untitled_folder() {
    const fs::path root = fresh_dir("first_save_root");
    struct Gone {
        fs::path p;
        ~Gone() {
            std::error_code ec;
            fs::remove_all(p, ec);
        }
    } gone{root};
    const fs::path untitled = root / "Untitled";
    fs::create_directories(untitled);
    EngineControlServer::Options opts;
    opts.sessions_root = root.string();
    model::Snapshot start = RealEngine::start_document(untitled);
    start.settings.name = "Bass";
    opts.initial_document = std::make_shared<model::Snapshot>(start);
    RealEngine real(untitled, opts, false, true);
    std::string error;
    CHECK(real.connect(error));
    api::Inbox in;
    CHECK(touch(untitled / "Audio Files" / "notes.txt"));
    std::string bytes;
    CHECK(model::serialize(start, model::WriteInfo{"test", 1}, bytes, error));
    const fs::path file = root / "Bass" / "Bass.sonora";
    api::ModelRequest save;
    save.action = api::ModelAction::Save;
    save.op = api::wire::encode_save(file.string(), bytes);
    const auto saved = [&](uint64_t seq, std::string* message = nullptr) {
        api::CommandReply got;
        const bool answered = until(real, in, [&]() {
            for (const api::CommandReply& r : in.replies)
                if (r.seq == seq) got = r;
            return got.seq == seq;
        });
        if (message != nullptr) *message = got.message;
        return answered && got.result == DispatchResult::Ok;
    };
    std::string message;
    CHECK(saved(real.submit(save), &message));
    if (!message.empty()) std::printf("  save: %s\n", message.c_str());
    const std::string named = (root / "Bass").string();
    CHECK(until(real, in, [&]() { return last_folder(in) != nullptr && last_folder(in)->text == named; }));
    CHECK(last_folder(in) != nullptr && (last_folder(in)->flags & api::kFolderUntitled) == 0);
    CHECK(*real.session().folder() == named);
    CHECK(!fs::exists(untitled));
    CHECK(fs::is_regular_file(file));
    CHECK(fs::exists(root / "Bass" / "Audio Files" / "notes.txt"));
    platform::FolderLock probe;
    CHECK(probe.acquire(named, error) == platform::FolderLock::Result::Busy);

    // Named now: the next Save writes in place.
    const std::size_t announced = std::count_if(in.events.begin(), in.events.end(), [](const auto& e) {
        return e.kind == api::EventKind::SessionFolder;
    });
    CHECK(saved(real.submit(save)));
    CHECK(std::count_if(in.events.begin(), in.events.end(), [](const auto& e) {
              return e.kind == api::EventKind::SessionFolder;
          }) == static_cast<std::ptrdiff_t>(announced));
    CHECK(*real.session().folder() == named);
}

// ADR-0018 update of 2026-11-03: an untitled session is autosaved, so a
// crash before the first Save keeps its edits, not only its takes. The
// first Save covers it and takes it away; a new session discards it, and
// the folder it was alone in goes as an empty one does.
void an_untitled_session_is_autosaved() {
    const fs::path root = fresh_dir("untitled_autosave_root");
    struct Gone {
        fs::path p;
        ~Gone() {
            std::error_code ec;
            fs::remove_all(p, ec);
        }
    } gone{root};
    const fs::path untitled = root / "Untitled";
    fs::create_directories(untitled);
    EngineControlServer::Options opts;
    opts.sessions_root = root.string();
    opts.autosave_period_ms = 50;
    const model::Snapshot start = RealEngine::start_document(untitled);
    opts.initial_document = std::make_shared<model::Snapshot>(start);
    RealEngine real(untitled, opts, false, true);
    std::string error;
    CHECK(real.connect(error));
    api::Inbox in;
    const auto answered = [&](uint64_t seq) {
        api::CommandReply got;
        const bool seen = until(real, in, [&]() {
            for (const api::CommandReply& r : in.replies)
                if (r.seq == seq) got = r;
            return got.seq == seq;
        });
        return seen && got.result == DispatchResult::Ok;
    };
    model::SessionSettings settings = start.settings;
    const auto rename = [&](const std::string& name) {
        settings.name = name;
        api::ModelRequest m;
        m.action = api::ModelAction::Apply;
        std::string e;
        model::encode_operation(model::SetSettings{settings}, m.op, e);
        return answered(real.submit(m));
    };
    const auto read = [](const fs::path& p) {
        std::ifstream f(p, std::ios::binary);
        std::stringstream s;
        s << f.rdbuf();
        return s.str();
    };

    const fs::path autosave = untitled / "Session File Backups" / "Untitled.autosave.sonora";
    CHECK(rename("Before any save"));
    CHECK(wait_for([&]() { return real.engine().server().autosaves() == 1 && fs::exists(autosave); }));
    const std::string written = read(autosave);
    std::uint64_t generation = 0;
    CHECK(model::file_save_generation(written, generation) && generation == 1);
    CHECK(written.find("\"Before any save\"") != std::string::npos);

    // The first Save names the folder and covers the autosave.
    std::string bytes;
    model::Snapshot named = start;
    named.settings = settings;
    CHECK(model::serialize(named, model::WriteInfo{"test", 1}, bytes, error));
    const fs::path file = root / "Bass" / "Bass.sonora";
    api::ModelRequest save;
    save.action = api::ModelAction::Save;
    save.op = api::wire::encode_save(file.string(), bytes);
    CHECK(answered(real.submit(save)));
    CHECK(*real.session().folder() == (root / "Bass").string());
    CHECK(fs::is_regular_file(file));
    CHECK(!fs::exists(root / "Bass" / "Session File Backups" / "Untitled.autosave.sonora"));
    // From then on the session's own autosave, beside its file.
    CHECK(rename("Named"));
    CHECK(wait_for([&]() { return fs::exists(session_files::autosave_file_of(file.string())); }));
    CHECK(!fs::exists(root / "Bass" / "Session File Backups" / "Untitled.autosave.sonora"));

    // A new session, autosaved untitled, then left for another new one: its
    // autosave goes, and the folder with it.
    api::ModelRequest load;
    load.action = api::ModelAction::Load;
    load.op = api::wire::encode_load("", bytes);
    CHECK(answered(real.submit(load)));
    const fs::path second = root / "Untitled";
    CHECK(*real.session().folder() == second.string());
    const fs::path second_autosave = second / "Session File Backups" / "Untitled.autosave.sonora";
    const uint64_t before = real.engine().server().autosaves();
    CHECK(rename("Abandoned"));
    CHECK(wait_for([&]() { return real.engine().server().autosaves() > before && fs::exists(second_autosave); }));
    CHECK(answered(real.submit(load)));
    CHECK(*real.session().folder() != second.string());
    CHECK(!fs::exists(second));
}

// The round trip kept per machine (ADR-0019, update of 2026-10-26): the
// source the start chose stands for a late client too, and a measured or
// manual L is written to the machine's file under the server's key; the
// file is never touched without one.
void the_round_trip_is_kept_for_the_machine() {
    const fs::path conf_dir = fresh_dir("latency_conf");
    const std::string file = machine_latency_file(conf_dir.string());
    EngineControlServer::Options opts;
    opts.latency_source = api::LatencySource::Backend;
    opts.latency_file = file;
    opts.latency_key = {"UMC1820 Pro", 48000, 128};
    RealEngine real(fresh_dir("latency"), opts);
    std::string error;
    CHECK(real.connect(error));
    api::Inbox in;
    const auto latest = [&]() -> const api::EngineEvent* {
        for (auto it = in.events.rbegin(); it != in.events.rend(); ++it) {
            if (it->kind == api::EventKind::Latency) return &*it;
        }
        return nullptr;
    };
    CHECK(until(real, in, [&]() { return latest() != nullptr; }));
    CHECK(latest() && api::latency_source(latest()->flags) == api::LatencySource::Backend);
    KeptLatency kept;
    CHECK(!load_machine_latency(file, opts.latency_key, kept));

    api::CommandRequest set;
    set.command = "latency.set";
    set.argument = "250";
    const uint64_t seq = real.send(set);
    CHECK(until(real, in, [&]() {
        for (const auto& r : in.replies) {
            if (r.seq == seq) return r.result == DispatchResult::Ok;
        }
        return false;
    }));
    CHECK(real.session().input_latency() == 250);
    // latency.set writes the file before it answers.
    CHECK(load_machine_latency(file, opts.latency_key, kept) && kept.frames == 250 &&
          kept.source == api::LatencySource::Manual);

    api::CommandRequest measure;
    measure.command = "latency.measure";
    measure.argument = "2:" + std::to_string(kTracks);
    real.send(measure);
    // About 1.5 s of real time: three pings of two quarter-second windows.
    const auto end = Clock::now() + std::chrono::seconds(6);
    while (Clock::now() < end) {
        real.poll(in);
        if (latest() && api::latency_status(latest()->flags) != api::LatencyStatus::Measuring &&
            api::latency_status(latest()->flags) != api::LatencyStatus::Idle) {
            break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    CHECK(latest() && api::latency_status(latest()->flags) == api::LatencyStatus::Measured);
    CHECK(real.session().input_latency() == RealEngine::kCableFrames);
    // Written on the control thread just after the event is sent.
    CHECK(until(real, in, [&]() {
        return load_machine_latency(file, opts.latency_key, kept) &&
               kept.frames == RealEngine::kCableFrames &&
               kept.source == api::LatencySource::Measured;
    }));
    // Every ping was said while it ran.
    std::size_t progress = 0;
    for (const auto& e : in.events) {
        if (e.kind == api::EventKind::Latency &&
            api::latency_status(e.flags) == api::LatencyStatus::Measuring) {
            ++progress;
        }
    }
    CHECK(progress >= 3);

    // A client attaching now is greeted with L as it stands, once.
    const std::vector<api::EngineEvent> late = late_greeting(real, in);
    std::size_t latency_events = 0;
    for (const auto& e : late) {
        if (e.kind != api::EventKind::Latency) continue;
        ++latency_events;
        CHECK(e.frame == RealEngine::kCableFrames &&
              api::latency_source(e.flags) == api::LatencySource::Measured && e.insert == 2);
    }
    CHECK(latency_events == 1);
    std::error_code ec;
    fs::remove_all(conf_dir, ec);
}

// The server's own figure stands in for L when nothing else gave one, also
// when the outputs get connected after the start chose (#152 N3): the
// control thread reads it again while the source is None, and never once
// another source gave L.
void the_backend_figure_follows_a_late_connection() {
    RealEngine real(fresh_dir("latency_late"), {});
    std::string error;
    CHECK(real.connect(error));
    api::Inbox in;
    const auto latest = [&]() -> const api::EngineEvent* {
        for (auto it = in.events.rbegin(); it != in.events.rend(); ++it) {
            if (it->kind == api::EventKind::Latency) return &*it;
        }
        return nullptr;
    };
    CHECK(until(real, in, [&]() { return latest() != nullptr; }));
    CHECK(latest() && api::latency_source(latest()->flags) == api::LatencySource::None &&
          latest()->frame == 0);

    real.audio().set_reported_latency(412);
    CHECK(until(real, in, [&]() {
        return latest() && api::latency_source(latest()->flags) == api::LatencySource::Backend &&
               latest()->frame == 412;
    }));
    CHECK(real.session().input_latency() == 412);

    api::CommandRequest set;
    set.command = "latency.set";
    set.argument = "250";
    const uint64_t seq = real.send(set);
    CHECK(until(real, in, [&]() {
        for (const auto& r : in.replies) {
            if (r.seq == seq) return r.result == DispatchResult::Ok;
        }
        return false;
    }));
    real.audio().set_reported_latency(600);
    // Longer than the re-read's period.
    std::this_thread::sleep_for(std::chrono::milliseconds(1200));
    real.poll(in);
    CHECK(real.session().input_latency() == 250);
    CHECK(latest() && api::latency_source(latest()->flags) == api::LatencySource::Manual &&
          latest()->frame == 250);
}

// #150 review, item 2: a Load of a folder accepted any directory, such as
// ~/Music, entered it untitled (making "Audio Files/" there), and the first
// Save then renamed it. Only a session folder is entered: one with "Audio
// Files/", or a folder of the sessions root.
void a_folder_load_enters_only_a_session_folder() {
    const fs::path root = fresh_dir("folder_load_root");
    const fs::path elsewhere = fresh_dir("folder_load_elsewhere");
    struct Gone {
        fs::path a, b;
        ~Gone() {
            std::error_code ec;
            fs::remove_all(a, ec);
            fs::remove_all(b, ec);
        }
    } gone{root, elsewhere};
    const fs::path first = root / "Untitled";
    fs::create_directories(first);
    EngineControlServer::Options opts;
    opts.sessions_root = root.string();
    const model::Snapshot start = RealEngine::start_document(first);
    opts.initial_document = std::make_shared<model::Snapshot>(start);
    RealEngine real(first, opts, false, true);
    std::string error;
    CHECK(real.connect(error));
    api::Inbox in;
    std::string bytes;
    CHECK(model::serialize(start, model::WriteInfo{"test", 1}, bytes, error));
    const auto load = [&](const fs::path& folder, std::string& message) {
        api::ModelRequest m;
        m.action = api::ModelAction::Load;
        m.op = api::wire::encode_load(folder.string(), bytes);
        const uint64_t seq = real.submit(m);
        api::CommandReply got;
        const bool answered = until(real, in, [&]() {
            for (const api::CommandReply& r : in.replies)
                if (r.seq == seq) got = r;
            return got.seq == seq;
        });
        message = got.message;
        return answered && got.result == DispatchResult::Ok;
    };
    std::string message;
    const fs::path music = elsewhere / "Music";
    fs::create_directories(music);
    CHECK(touch(music / "song.flac"));
    CHECK(!load(music, message));
    CHECK(message.find("not a session folder") != std::string::npos);
    CHECK(!fs::exists(music / "Audio Files"));
    CHECK(*real.session().folder() == first.string());

    const fs::path recording = elsewhere / "Rec";
    fs::create_directories(recording / "Audio Files");
    CHECK(load(recording, message));
    CHECK(*real.session().folder() == recording.string());

    const fs::path bare = root / "Untitled 3";
    fs::create_directories(bare);
    CHECK(load(fs::path(root.string() + "/./Untitled 3/"), message));
    CHECK(fs::is_directory(bare / "Audio Files"));
}

// mix.bounce on the real engine (ui.mixer.bounce): a refusal answers the
// command and leaves no event; a bounce says Running then Done with the
// file's path, the file is there, a client attaching later is told how it
// ended, and a cancel with none running is refused.
void a_bounce_reaches_the_interface() {
    const fs::path dir = fresh_dir("bounce");
    fs::create_directories(dir / "Audio Files");
    constexpr int64_t kFrames = 24000;
    {
        WavWriter w;
        CHECK(w.open((dir / "Audio Files" / "s.wav").string(), 48000, 1,
                     WavWriter::Format::Float32, 0));
        const std::vector<float> data(kFrames, 0.25f);
        CHECK(w.write(data.data(), data.size()) && w.close());
    }
    model::Document doc(RealEngine::start_document(dir));
    std::string error;
    model::ReplicationUpdate u;
    model::AddSource add;
    add.source.id = doc.current().next_id;
    add.source.path = "Audio Files/s.wav";
    add.source.channels = 1;
    add.source.length = kFrames;
    add.source.format = model::AudioFormat::Float32;
    CHECK(doc.apply(add, u, error));
    model::PlaceRegion place;
    place.playlist = doc.current().edit->tracks[0]->active_playlist;
    place.region.id = doc.current().next_id;
    place.region.name = "r";
    place.region.position = 0;
    place.region.length = kFrames;
    place.region.channels.push_back({add.source.id, 0});
    place.split_right_id = place.region.id + 100;
    CHECK(doc.apply(place, u, error));
    EngineControlServer::Options opts;
    opts.initial_document = std::make_shared<model::Snapshot>(doc.current());
    RealEngine real(dir, opts);
    CHECK(real.connect(error));
    api::Inbox in;
    const auto run = [&](const char* id, const char* arg) {
        api::CommandRequest c;
        c.command = id;
        c.argument = arg;
        const uint64_t seq = real.send(c);
        api::CommandReply out{seq, DispatchResult::UnknownCommand, "no reply"};
        until(real, in, [&]() {
            for (const auto& r : in.replies) {
                if (r.seq == seq) {
                    out = r;
                    return true;
                }
            }
            return false;
        });
        return out;
    };
    const auto bounce_events = [&](const std::vector<api::EngineEvent>& from) {
        std::vector<api::EngineEvent> out;
        for (const auto& e : from) {
            if (e.kind == api::EventKind::Bounce) out.push_back(e);
        }
        return out;
    };
    CHECK(real.hello().capabilities[1] == api::kCapabilityBounce);
    const api::CommandReply none = run("mix.bounce_cancel", "");
    CHECK(none.result == DispatchResult::Failed && none.message == "no bounce is running");
    CHECK(run("mix.bounce", "mode=sideways").result == DispatchResult::Failed);
    CHECK(run("mix.bounce", "start=100 end=100").result == DispatchResult::Failed);
    CHECK(bounce_events(in.events).empty());

    CHECK(run("mix.bounce", "mode=offline format=float32 name=Take 1").result ==
          DispatchResult::Ok);
    CHECK(until(real, in, [&]() {
        const auto ev = bounce_events(in.events);
        return !ev.empty() && ev.back().flags == static_cast<uint32_t>(api::BounceState::Done);
    }));
    const auto ev = bounce_events(in.events);
    CHECK(ev.front().flags == static_cast<uint32_t>(api::BounceState::Running));
    // ADR-0306: the first line is the relative path, the second the absolute one.
    api::BounceReport done;
    std::string done_why;
    CHECK(api::parse_bounce_report(ev.back().text, done, done_why));
    CHECK(done.line == "Bounced Files/Take 1_01.wav" && ev.back().insert == static_cast<uint64_t>(kFrames));
    CHECK(done.dropout_count == 0 && done.dropouts.empty());
    CHECK(done.absolute_path == fs::absolute(dir / done.line).lexically_normal().string());
    CHECK(fs::exists(dir / done.line));

    const std::vector<api::EngineEvent> late = late_greeting(real, in);
    const auto held = bounce_events(late);
    CHECK(held.size() == 1 && held[0].flags == static_cast<uint32_t>(api::BounceState::Done));
    // ADR-0263: a source is refused by name, real time takes the main mix
    // only, and a track source renders one file, or a folder with each=1.
    const std::string source_track = std::to_string(doc.current().edit->tracks[0]->id);
    const api::CommandReply no_track = run("mix.bounce", "source=tracks:424242");
    CHECK(no_track.result == DispatchResult::Failed &&
          no_track.message.find("track 424242") != std::string::npos);
    const api::CommandReply no_output = run("mix.bounce", "source=output:424242");
    CHECK(no_output.result == DispatchResult::Failed &&
          no_output.message.find("output 424242") != std::string::npos);
    const api::CommandReply live =
        run("mix.bounce", ("mode=realtime source=tracks:" + source_track).c_str());
    CHECK(live.result == DispatchResult::Failed &&
          live.message.find("real time records the live main mix only") != std::string::npos);
    // A refused bounce sends no event, so waiting for one would never end
    // (it held CI for two hours once): the wait is only for an accepted one,
    // and it ends on any state that is not Running.
    const auto bounced = [&](const std::string& arg) {
        const size_t before = bounce_events(in.events).size();
        const api::CommandReply started = run("mix.bounce", arg.c_str());
        CHECK(started.result == DispatchResult::Ok);
        if (started.result != DispatchResult::Ok) {
            std::fprintf(stderr, "mix.bounce %s: %s\n", arg.c_str(), started.message.c_str());
            return api::EngineEvent{};
        }
        until(real, in, [&]() {
            const auto e = bounce_events(in.events);
            return e.size() > before &&
                   e.back().flags != static_cast<uint32_t>(api::BounceState::Running);
        });
        return bounce_events(in.events).back();
    };
    const api::EngineEvent solo =
        bounced("format=float32 source=tracks:" + source_track + " name=Solo");
    CHECK(solo.flags == static_cast<uint32_t>(api::BounceState::Done));
    // ADR-0306: the report's first line is the relative path.
    api::BounceReport solo_report;
    std::string solo_why;
    CHECK(api::parse_bounce_report(solo.text, solo_report, solo_why));
    CHECK(solo_report.line == "Bounced Files/Solo_01.wav");
    const api::EngineEvent each =
        bounced("format=float32 each=1 source=tracks:" + source_track + " name=Each");
    CHECK(each.flags == static_cast<uint32_t>(api::BounceState::Done));
    CHECK(each.text == "Bounced Files/Each Stems");
    CHECK(each.insert == 1);
    // ADR-0302: preroll is honoured, the warm-up is not in the file, and a
    // range without a name is stamped with its times.
    const api::EngineEvent ranged = bounced("format=float32 start=4800 end=9600 preroll=96000");
    CHECK(ranged.flags == static_cast<uint32_t>(api::BounceState::Done));
    CHECK(ranged.insert == 4800);
    CHECK(ranged.text.find(" Bounce 00m00s") != std::string::npos);
    // Render in place (ADR-0051): each refusal says why, no render starts and
    // no Render event is sent. The rolling render is test_render_in_place's.
    const std::string track = "track=" + std::to_string(doc.current().edit->tracks[0]->id);
    const api::CommandReply no_render = run("track.render_cancel", "");
    CHECK(no_render.result == DispatchResult::Failed && no_render.message == "no render is running");
    CHECK(run("track.freeze", "").result == DispatchResult::Failed);
    for (const char* id : {"track.freeze", "track.commit", "track.process_selection"}) {
        const api::CommandReply r = run(id, (track + " start=10 end=900").c_str());
        CHECK(r.result == DispatchResult::Failed);
        CHECK(r.message.find("no active plug-in insert") != std::string::npos);
    }
    const api::CommandReply thaw = run("track.unfreeze", track.c_str());
    CHECK(thaw.result == DispatchResult::Failed && thaw.message.find("is not frozen") != std::string::npos);
    for (const auto& e : in.events) CHECK(e.kind != api::EventKind::Render);
}

// Protocol 63 (ADR-0031 §6): session.consolidate renders on a worker and
// the control thread commits it, so the replicas see one "Consolidate"
// compound and the Consolidate events run Running ... Done; a take open
// refuses it, a bad range or track refuses it in the reply, and a failure
// is a standing event, not a status line.
void consolidate_command_renders_off_the_control_thread() {
    const fs::path dir = fresh_dir("consolidate");
    fs::create_directories(dir / "Audio Files");
    model::Document doc(RealEngine::start_document(dir));
    const model::TrackEdit& t = *doc.current().edit->tracks[0];
    const model::Id track = t.id, playlist = t.active_playlist;
    const uint16_t channels = t.channels;
    const uint32_t rate = doc.current().settings.sample_rate;
    constexpr uint64_t kFrames = 96000;
    {
        WavWriter w;
        CHECK(w.open((dir / "Audio Files" / "a.wav").string(), rate, channels,
                     WavWriter::Format::Float32, 0));
        const std::vector<float> block(kFrames * channels, 0.5f);
        CHECK(w.write(block.data(), kFrames) && w.close());
    }
    std::string err;
    model::ReplicationUpdate u;
    model::AddSource add;
    add.source.id = doc.current().next_id;
    add.source.path = "Audio Files/a.wav";
    add.source.channels = channels;
    add.source.length = static_cast<int64_t>(kFrames);
    add.source.format = model::AudioFormat::Float32;
    CHECK(doc.apply(add, u, err));
    model::PlaceRegion place;
    place.playlist = playlist;
    place.region.id = doc.current().next_id;
    place.region.name = "r";
    place.region.position = 0;
    place.region.length = static_cast<int64_t>(kFrames);
    for (uint16_t c = 0; c < channels; ++c) place.region.channels.push_back({add.source.id, c});
    place.split_right_id = place.region.id + 1;
    CHECK(doc.apply(place, u, err));

    EngineControlServer::Options opts;
    opts.initial_document = std::make_shared<model::Snapshot>(doc.current());
    RealEngine real(dir, opts);
    std::string error;
    CHECK(real.connect(error));
    api::Inbox in;
    const auto replied = [&](uint64_t seq, DispatchResult want) {
        return until(real, in, [&]() {
            for (const auto& r : in.replies) {
                if (r.seq == seq) return r.result == want;
            }
            return false;
        });
    };
    const auto last_state = [&]() -> int {
        int state = -1;
        for (const auto& e : in.events) {
            if (e.kind == api::EventKind::Consolidate) state = static_cast<int>(e.flags);
        }
        return state;
    };
    const auto consolidate = [&](int64_t start, int64_t end) {
        api::ConsolidateArgument a;
        a.track = track;
        a.start = start;
        a.end = end;
        api::CommandRequest r;
        r.command = "session.consolidate";
        r.argument = api::format_consolidate_argument(a);
        return real.send(r);
    };
    const auto cancel = [&]() {
        api::CommandRequest r;
        r.command = "session.consolidate_cancel";
        return real.send(r);
    };

    // Refused in the reply: nothing running to cancel, a bad argument, a range
    // that holds no region, an unknown track.
    CHECK(replied(cancel(), DispatchResult::Failed));
    api::CommandRequest junk;
    junk.command = "session.consolidate";
    junk.argument = "track=1";
    CHECK(replied(real.send(junk), DispatchResult::Failed));
    // ADR-0288: a batch with a track that is not there is refused whole;
    // the first track alone is never consolidated.
    junk.argument = "tracks=" + std::to_string(track) + ",999999 start=0 end=" + std::to_string(kFrames);
    CHECK(replied(real.send(junk), DispatchResult::Failed));
    CHECK(replied(consolidate(static_cast<int64_t>(kFrames) + 10, static_cast<int64_t>(kFrames) + 20),
                  DispatchResult::Failed));
    CHECK(last_state() == -1);

    // A take open refuses it.
    api::CommandRequest arm;
    arm.command = "track.toggle_arm";
    arm.target = 0;
    CHECK(replied(real.send(arm), DispatchResult::Ok));
    api::CommandRequest rec;
    rec.command = "transport.record";
    CHECK(replied(real.send(rec), DispatchResult::Ok));
    CHECK(until(real, in, [&]() { return real.session().recording_take() != 0; }));
    const uint64_t refused = consolidate(0, 48000);
    CHECK(replied(refused, DispatchResult::Failed));
    for (const auto& r : in.replies) {
        if (r.seq == refused) CHECK(r.message.find("stop recording") != std::string::npos);
    }
    api::CommandRequest stop;
    stop.command = "transport.stop";
    CHECK(replied(real.send(stop), DispatchResult::Ok));
    CHECK(until(real, in, [&]() { return !real.session().takes_closing(); }));
    in.clear();

    // The render: Running first, Done last, the file written, and one
    // Consolidate compound reaches the replica.
    CHECK(replied(consolidate(0, 48000), DispatchResult::Ok));
    CHECK(until(real, in, [&]() { return last_state() == static_cast<int>(api::kConsolidateDone); }));
    bool running_first = false;
    for (const auto& e : in.events) {
        if (e.kind == api::EventKind::Consolidate) {
            running_first = e.flags == api::kConsolidateRunning && e.insert == track;
            break;
        }
    }
    CHECK(running_first);
    for (const auto& e : in.events) {
        if (e.kind == api::EventKind::Consolidate && e.flags == api::kConsolidateDone) {
            CHECK(e.text.rfind("Audio Files/", 0) == 0 && fs::exists(dir / e.text));
        }
    }
    CHECK(std::count_if(in.model.begin(), in.model.end(), [](const api::ModelUpdate& m) {
              return m.kind == api::ModelUpdateKind::Op;
          }) == 1);

    // The outcome stands: a client that attaches later is sent it.
    EngineControlServer& server = real.engine().server();
    struct Got {
        std::mutex mutex;
        std::vector<std::string> frames;
    };
    auto got = std::make_shared<Got>();
    const auto rider = server.attach(
        [got](EngineControlServer::Frame frame) {
            std::lock_guard<std::mutex> lock(got->mutex);
            got->frames.push_back(*frame);
        },
        {});
    const auto late_state = [&]() {
        std::vector<std::string> frames;
        {
            std::lock_guard<std::mutex> lock(got->mutex);
            frames = got->frames;
        }
        api::wire::Reassembler reassembler;
        api::Inbox seen;
        std::string message, e;
        for (const std::string& f : frames) {
            if (reassembler.add(f, message, e) == api::wire::Reassembler::Result::Complete) {
                api::wire::decode_into(message, seen, e);
            }
        }
        int state = -1;
        for (const auto& ev : seen.events) {
            if (ev.kind == api::EventKind::Consolidate) state = static_cast<int>(ev.flags);
        }
        return state;
    };
    CHECK(until(real, in, [&]() { return late_state() == static_cast<int>(api::kConsolidateDone); }));
    server.detach(rider);
}

int main() {
    InProcessRig rig;
    const int failed = api::conformance::run(rig);
    if (failed != 0) {
        std::fprintf(stderr, "%d conformance check(s) failed on InProcessEngine\n", failed);
        ++failures;
    }
    same_commands_as_the_fake();
    publisher_is_paced();
    publisher_reads_the_session();
    fatal_backend_reaches_the_interface();
    take_failure_reaches_the_interface();
    loop_record_on_the_real_engine();
    large_snapshot_crosses_in_frames();
    housekeeping_and_early_events();
    no_plugin_hosting_yet();
    resync_applies_the_mix();
    a_client_leaving_releases_its_touches();
    live_send_and_aux_rides();
    midi_budget_at_open_and_its_notice();
    snapshot_parts_are_paced_and_held();
    what_waits_behind_a_snapshot_is_bounded();
    resyncs_share_one_snapshot();
    consolidate_command_renders_off_the_control_thread();
    a_sequence_over_a_part_opens_in_parts();
    a_save_during_a_take_follows_a_checkpoint();
    recovery_offer_at_start_and_after_a_take();
    a_take_just_punched_out_is_never_offered();
    the_session_folder_follows_the_load();
    a_load_waits_for_the_save_before_it();
    a_new_session_gets_its_own_untitled_folder();
    a_template_opens_in_a_new_untitled_folder();
    the_first_save_names_the_untitled_folder();
    an_untitled_session_is_autosaved();
    the_round_trip_is_kept_for_the_machine();
    the_backend_figure_follows_a_late_connection();
    a_folder_load_enters_only_a_session_folder();
    the_engine_autosaves_a_session_with_a_file();
    save_as_moves_the_autosave_with_the_session();
    a_reopened_session_keeps_the_crash_autosave();
    a_failed_autosave_is_tried_again();
    no_take_while_a_save_as_copies();
    automation_write_on_the_real_engine();
    write_trim_on_the_real_engine();
    a_load_while_rolling_writes_nothing();
    play_then_load_writes_nothing();
    a_pass_with_every_lane_dropped_leaves_write();
    a_reorder_while_latched_files_the_ride_under_its_track();
    a_touch_release_returns_to_the_static_value();
    a_removal_while_latched_drops_the_ride();
    a_bounce_reaches_the_interface();
    if (failures) return EXIT_FAILURE;
    std::printf("control: ok\n");
    return EXIT_SUCCESS;
}
