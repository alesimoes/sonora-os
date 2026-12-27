// SPDX-License-Identifier: GPL-3.0-or-later
//
// ADR-0248, amendment of 2026-12-27, on drivers/fake. The outputs' device
// apart from the input's: headphones chosen beside an interface, kept when
// the input moves, played around while they are gone and gone back to when
// they return; a patch made by hand stands. Then the control server: the
// AudioOutput event and audio.output.select over the wire, and a stream lost
// during a take: the take is closed, no Fatal is said, and the next take
// records on the stream opened again.
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "sonora/api/audio_device.h"
#include "sonora/api/audio_output.h"
#include "sonora/engine_control_in_process.h"
#include "sonora/fake_backend.h"
#include "sonora/playback_device.h"
#include "sonora/session.h"
#include "sonora/switchable_backend.h"

namespace {

int failures = 0;

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++failures;                                                          \
        }                                                                        \
    } while (0)

namespace fs = std::filesystem;
using namespace sonora;

constexpr const char* kHeadphones = "WH-1000XM4";
constexpr const char* kInterface = "UMC1820 Pro";
constexpr const char* kOnboard = "Built-in Audio Pro";

bool mentions(const std::string& text, const char* what) {
    return text.find(what) != std::string::npos;
}

class Silent final : public backend::ProcessCallback {
public:
    void process(const backend::AudioBlock&) noexcept override {}
};

struct Machine {
    FakeBackend::Mode mode = FakeBackend::Mode::Synchronous;
    FakeBackend* newest = nullptr;

    SwitchableBackend::Factory factory() {
        return [this]() -> std::unique_ptr<backend::AudioBackend> {
            FakeBackend::Config cfg;
            cfg.devices = {FakeBackend::umc1820(), FakeBackend::onboard(),
                           {kHeadphones, 0, 2, false, 0}};
            cfg.mode = mode;
            auto b = std::make_unique<FakeBackend>(cfg);
            newest = b.get();
            return b;
        };
    }
};

bool plays_on(const Machine& m, const char* device) {
    return m.newest->output_link(0).rfind(std::string(device) + ":", 0) == 0 &&
           m.newest->output_link(1).rfind(std::string(device) + ":", 0) == 0;
}

void the_outputs_go_where_chosen() {
    Machine m;
    SwitchableBackend audio(m.factory());
    Silent session;
    std::string error, why;
    CHECK(audio.open({"sonora", 4, 2, 48000, kInterface}, session, error) && audio.activate(error));
    audio.connect_inputs_in_order();
    CHECK(audio.connect_outputs_in_order() == 2);
    CHECK(audio.chooses_output());
    CHECK((audio.output_report() == api::AudioOutputReport{"", kInterface, ""}));

    CHECK(audio.choose_output(kHeadphones, why) && why.empty());
    CHECK(plays_on(m, kHeadphones));
    CHECK(audio.in_use() == kInterface && audio.connected_input_count() == 4);
    CHECK((audio.output_report() == api::AudioOutputReport{kHeadphones, kHeadphones, ""}));

    // Refused in words, and the outputs stay.
    CHECK(!audio.choose_output("HDMI", why) && mentions(why, "not connected"));
    CHECK(plays_on(m, kHeadphones) && audio.output_report().refused == why);
    CHECK(audio.output_report().chosen == kHeadphones);

    // The input moves, which opens another backend: the choice stands.
    CHECK(audio.switch_to(kOnboard, why));
    CHECK(audio.in_use() == kOnboard && plays_on(m, kHeadphones));

    // Back to following the input.
    CHECK(audio.choose_output("", why));
    CHECK(plays_on(m, kOnboard) && audio.output_report().refused.empty());
}

void a_chosen_device_is_returned_to() {
    Machine m;
    SwitchableBackend audio(m.factory());
    Silent session;
    std::string error, why;
    CHECK(audio.open({"sonora", 4, 2, 48000, kInterface, kHeadphones}, session, error) &&
          audio.activate(error));
    audio.connect_inputs_in_order();
    audio.connect_outputs_in_order();
    CHECK(plays_on(m, kHeadphones));
    CHECK(!audio.return_to_output());

    // Gone: the housekeeping connects what there is, and the choice stands.
    CHECK(m.newest->unplug(kHeadphones));
    CHECK(audio.connected_output_count() == 0 && audio.output_report().current.empty());
    CHECK(audio.connect_outputs_in_order() == 2 && plays_on(m, kInterface));
    CHECK(!audio.return_to_output());
    CHECK((audio.output_report() == api::AudioOutputReport{kHeadphones, kInterface, ""}));

    CHECK(m.newest->replug(kHeadphones));
    CHECK(audio.return_to_output());
    CHECK(plays_on(m, kHeadphones));

    // A stream that stopped has no device until one is opened again, on the
    // same input and output.
    m.newest->inject_server_loss();
    CHECK(audio.let_go() && !audio.let_go());
    CHECK(!audio.fatal() && !audio.has_backend());
    CHECK(!audio.return_to_output());
    CHECK(audio.report().reason.size() > 0);
    CHECK(audio.try_open(kInterface, why));
    CHECK(audio.in_use() == kInterface && plays_on(m, kHeadphones));
}

// The phone's listener is linked to the outputs when the headphones drop, and
// again when they come back: its links are not a place the engine is heard.
void the_sound_returns_while_the_phone_listens() {
    Machine m;
    SwitchableBackend audio(m.factory());
    Silent session;
    std::string error;
    CHECK(audio.open({"sonora", 4, 2, 48000, kInterface, kHeadphones}, session, error) &&
          audio.activate(error));
    audio.connect_inputs_in_order();
    audio.connect_outputs_in_order();
    m.newest->listen_to_outputs(true);
    CHECK(audio.connected_output_count() == 2 && plays_on(m, kHeadphones));

    CHECK(m.newest->unplug(kHeadphones));
    CHECK(audio.connected_output_count() == 0);
    CHECK(audio.connect_outputs_in_order() == 2 && plays_on(m, kInterface));

    CHECK(m.newest->replug(kHeadphones));
    CHECK(audio.return_to_output() && plays_on(m, kHeadphones));
}

// With no interface the outputs are where every other program plays, and
// follow when the operator picks headphones in the desktop's settings.
void the_outputs_follow_the_system() {
    Machine m;
    SwitchableBackend audio(m.factory());
    Silent session;
    std::string error, why;
    CHECK(audio.open({"sonora", 2, 2, 48000, kOnboard}, session, error) && audio.activate(error));
    audio.connect_inputs_in_order();
    audio.connect_outputs_in_order();
    CHECK(plays_on(m, kOnboard) && !audio.return_to_output());

    m.newest->set_system_output(kHeadphones);
    CHECK(audio.return_to_output() && plays_on(m, kHeadphones));
    CHECK((audio.output_report() == api::AudioOutputReport{"", kHeadphones, ""}));
    CHECK(!audio.return_to_output());
    m.newest->set_system_output(kOnboard);
    CHECK(audio.return_to_output() && plays_on(m, kOnboard));

    // A device chosen in Preferences is not moved by the desktop.
    CHECK(audio.choose_output(kInterface, why));
    m.newest->set_system_output(kHeadphones);
    CHECK(!audio.return_to_output() && plays_on(m, kInterface));

    // Recording from the interface plays through it, unless asked to follow.
    CHECK(audio.choose_output("", why) && audio.switch_to(kInterface, why));
    m.newest->set_system_output(kHeadphones);
    CHECK(!audio.return_to_output() && plays_on(m, kInterface));
    CHECK(std::string(api::kAudioOutputSystem) == backend::kFollowSystemOutput);
    CHECK(audio.choose_output(api::kAudioOutputSystem, why) && why.empty());
    CHECK(plays_on(m, kHeadphones));
    m.newest->set_system_output(kOnboard);
    CHECK(audio.return_to_output() && plays_on(m, kOnboard));
    CHECK(audio.output_report().chosen == api::kAudioOutputSystem);
}

// --- the control server ---

fs::path fresh(const char* what) {
    const fs::path p = fs::temp_directory_path() / (std::string("sonora_test_audio_output_") + what);
    std::error_code ec;
    fs::remove_all(p, ec);
    fs::create_directories(p, ec);   // create_dirs() makes the session's own folder only
    return p;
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

bool latest_output(const api::Inbox& in, api::AudioOutputReport& out) {
    bool found = false;
    for (const api::EngineEvent& e : in.events) {
        std::string why;
        if (e.kind == api::EventKind::AudioOutput && api::from_event(e, out, why)) found = true;
    }
    return found;
}

// The engine as engine/app wires it, on a fake that runs at a server's pace.
struct Rig {
    fs::path dir;
    Machine machine;
    std::unique_ptr<Session> session;
    std::unique_ptr<SwitchableBackend> audio;
    std::unique_ptr<InProcessEngine> engine;
    std::vector<std::string> kept;
    api::Inbox in;

    explicit Rig(const char* name) : dir(fresh(name)) {
        machine.mode = FakeBackend::Mode::Thread;
        SessionConfig cfg;
        cfg.dir = (dir / "session").string();
        cfg.track_count = 2;
        session = std::make_unique<Session>(cfg);
        audio = std::make_unique<SwitchableBackend>(machine.factory());
        std::string error;
        CHECK(session->create_dirs());
        CHECK(audio->open({"sonora", 2, 2, 48000, kInterface}, *session, error) &&
              audio->activate(error));
        audio->connect_inputs_in_order();
        audio->connect_outputs_in_order();
        session->disk().start();
        EngineControlServer::Options opts;
        opts.devices = audio.get();
        opts.housekeeping_period_ns = 5'000'000;
        opts.housekeeping = [this](EngineControlServer&) {
            std::string why;
            audio->try_open(kInterface, why);
        };
        opts.keep_output = [this](const std::string& device, std::string&) {
            kept.push_back(device);
            return true;
        };
        opts.audio_lost = [this]() { return audio->let_go(); };
        engine = std::make_unique<InProcessEngine>(*session, audio.get(), std::move(opts));
        CHECK(engine->connect(error));
    }
    ~Rig() {
        engine->shutdown();
        audio->deactivate();
        session->stop();
        engine.reset();
        std::error_code ec;
        fs::remove_all(dir, ec);
    }

    DispatchResult ask(const char* command, int target = -1, const std::string& argument = {}) {
        api::CommandRequest r;
        r.command = command;
        r.target = target;
        r.argument = argument;
        const uint64_t seq = engine->send(r);
        if (!until(*engine, in, [&]() { return reply(in, seq) != nullptr; })) {
            return DispatchResult::UnknownCommand;
        }
        return reply(in, seq)->result;
    }
};

void the_server_selects_an_output() {
    Rig r("server");
    const std::vector<std::string>& caps = r.engine->hello().capabilities;
    CHECK(std::find(caps.begin(), caps.end(), api::kCapabilityAudioOutput) != caps.end());
    api::AudioOutputReport out;
    CHECK(until(*r.engine, r.in, [&]() { return latest_output(r.in, out); }));
    CHECK(out.chosen.empty() && out.current == kInterface);

    r.in.clear();
    CHECK(r.ask(api::kCommandSelectAudioOutput, -1, kHeadphones) == DispatchResult::Ok);
    CHECK(until(*r.engine, r.in, [&]() {
        return latest_output(r.in, out) && out.current == kHeadphones;
    }));
    CHECK(out.chosen == kHeadphones && out.refused.empty());

    r.in.clear();
    CHECK(r.ask(api::kCommandSelectAudioOutput, -1, "HDMI") != DispatchResult::Ok);
    CHECK(until(*r.engine, r.in, [&]() {
        return latest_output(r.in, out) && mentions(out.refused, "not connected");
    }));
    CHECK(out.chosen == kHeadphones);

    // Never under a take, which goes on.
    CHECK(r.ask("track.toggle_arm", 0) == DispatchResult::Ok);
    CHECK(r.ask("transport.record") == DispatchResult::Ok);
    CHECK(r.ask(api::kCommandSelectAudioOutput, -1, "") != DispatchResult::Ok);
    CHECK(r.ask("transport.stop") == DispatchResult::Ok);
    r.engine->shutdown();
    CHECK(r.kept == std::vector<std::string>{kHeadphones});
}

void a_lost_stream_closes_the_take_and_comes_back() {
    Rig r("loss");
    CHECK(r.ask("track.toggle_arm", 0) == DispatchResult::Ok);
    CHECK(r.ask("transport.record") == DispatchResult::Ok);
    const auto playhead = [&]() { return r.engine->state().transport().playhead; };
    CHECK(until(*r.engine, r.in, [&]() { return playhead() > 4800; }));

    r.in.clear();
    r.machine.newest->inject_server_loss();
    const auto said = [&](api::EventKind kind, const char* what) {
        for (const api::EngineEvent& e : r.in.events) {
            if (e.kind == kind && mentions(e.text, what)) return true;
        }
        return false;
    };
    CHECK(until(*r.engine, r.in, [&]() {
        return said(api::EventKind::Notice, "The take was closed there");
    }));
    // The session is up and records again on the stream that was opened.
    CHECK(until(*r.engine, r.in, [&]() {
        api::AudioDeviceReport devices;
        std::string why;
        for (auto e = r.in.events.rbegin(); e != r.in.events.rend(); ++e) {
            if (e->kind != api::EventKind::AudioDevices) continue;
            return api::from_event(*e, devices, why) && devices.current == kInterface;
        }
        return false;
    }));
    const uint64_t closed_at = playhead();
    CHECK(r.ask("transport.record") == DispatchResult::Ok);
    CHECK(until(*r.engine, r.in, [&]() { return playhead() != closed_at; }));
    CHECK(r.ask("transport.stop") == DispatchResult::Ok);
    CHECK(!said(api::EventKind::Fatal, ""));
    // Both takes are on disk.
    const fs::path files = r.dir / "session" / "Audio Files";
    CHECK(fs::exists(files / "Audio 1_01.wav") && fs::exists(files / "Audio 1_02.wav"));
    r.engine->shutdown();
    CHECK(r.audio->retired() == 1 && r.audio->in_use() == kInterface);
}

}  // namespace

int main() {
    the_outputs_go_where_chosen();
    a_chosen_device_is_returned_to();
    the_sound_returns_while_the_phone_listens();
    the_outputs_follow_the_system();
    the_server_selects_an_output();
    a_lost_stream_closes_the_take_and_comes_back();
    if (failures != 0) {
        std::fprintf(stderr, "%d failure(s)\n", failures);
        return 1;
    }
    std::printf("audio_output_and_loss: all passed\n");
    return 0;
}
