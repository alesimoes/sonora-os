// SPDX-License-Identifier: GPL-3.0-or-later
//
// The audio device chosen while the engine runs (ADR-0248, protocol 78).
// SwitchableBackend on drivers/fake, run synchronously so every period is
// the test's: the engine starts with no device and opens one later; a
// switch while running stops the old stream before the new one calls the
// session; a refused switch, or one whose device will not open, keeps the
// device in use. Then the control server: the capability, the standing
// AudioDevices event, list and select over the wire, and a select kept as
// the Preferences device without a pending restart.
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "sonora/api/audio_device.h"
#include "sonora/api/engine_settings.h"
#include "sonora/engine_control_in_process.h"
#include "sonora/engine_settings_store.h"
#include "sonora/fake_backend.h"
#include "sonora/session.h"
#include "sonora/output_names.h"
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
using backend::AudioBackend;

bool mentions(const std::string& text, const char* what) { return text.find(what) != std::string::npos; }

class Counter final : public backend::ProcessCallback {
public:
    void process(const backend::AudioBlock&) noexcept override { ++calls; }
    uint64_t calls = 0;
};

// FakeBackend that will not open on one device, as a card another program
// holds: the one way open() fails for a device that is present.
class Refusing final : public AudioBackend {
public:
    Refusing(FakeBackend::Config cfg, std::string refused)
        : fake_(std::move(cfg)), refused_(std::move(refused)) {}
    std::vector<backend::PortInfo> physical_capture_ports() override {
        return fake_.physical_capture_ports();
    }
    std::vector<backend::PortInfo> physical_playback_ports() override {
        return fake_.physical_playback_ports();
    }
    bool open(const backend::BackendConfig& c, backend::ProcessCallback& cb,
              std::string& error) override {
        if (!refused_.empty() && c.capture_device == refused_) {
            error = "the device is busy";
            return false;
        }
        return fake_.open(c, cb, error);
    }
    bool activate(std::string& error) override { return fake_.activate(error); }
    int connect_inputs_in_order() override { return fake_.connect_inputs_in_order(); }
    int connected_input_count() const override { return fake_.connected_input_count(); }
    bool input_connected(uint32_t i) const override { return fake_.input_connected(i); }
    int connect_outputs_in_order() override { return fake_.connect_outputs_in_order(); }
    int connected_output_count() const override { return fake_.connected_output_count(); }
    bool choose_capture_device(const std::string& d) override { return fake_.choose_capture_device(d); }
    void deactivate() noexcept override { fake_.deactivate(); }
    uint32_t sample_rate() const override { return fake_.sample_rate(); }
    uint32_t buffer_frames() const override { return fake_.buffer_frames(); }
    uint32_t xruns() const override { return fake_.xruns(); }
    uint32_t clock_discontinuities() const override { return fake_.clock_discontinuities(); }
    bool fatal() const override { return fake_.fatal(); }
    std::string fatal_reason() const override { return fake_.fatal_reason(); }
    std::string capture_device() const override { return fake_.capture_device(); }

    FakeBackend fake_;

private:
    std::string refused_;
};

// The engine's factory, over fakes the test can reach: each one made is
// kept by address, so the test drives the newest one's periods.
struct Machine {
    std::vector<FakeBackend::Device> devices{FakeBackend::umc1820(), FakeBackend::onboard()};
    uint32_t rate = 48000;
    std::string refused;
    std::vector<Refusing*> made;

    SwitchableBackend::Factory factory() {
        return [this]() -> std::unique_ptr<AudioBackend> {
            FakeBackend::Config cfg;
            cfg.devices = devices;
            cfg.rate = rate;
            cfg.mode = FakeBackend::Mode::Synchronous;
            auto b = std::make_unique<Refusing>(cfg, refused);
            made.push_back(b.get());
            return b;
        };
    }
};

backend::BackendConfig config(const std::string& device) {
    return {"sonora", 4, 2, 48000, device};
}

void devices_are_grouped() {
    std::vector<backend::PortInfo> capture = {
        {"UMC1820 Pro", "UMC1820 Pro:capture_AUX0", 0, true},
        {"UMC1820 Pro", "UMC1820 Pro:capture_AUX1", 1, true},
        {"Built-in Audio Pro", "Built-in Audio Pro:capture_FL", 0, false},
    };
    std::vector<backend::PortInfo> playback = {
        {"UMC1820 Pro", "UMC1820 Pro:playback_AUX0", 0, true},
        {"HDMI Out", "HDMI Out:playback_FL", 0, false},
        {"HDMI Out", "HDMI Out:playback_FR", 1, false},
    };
    const std::vector<api::AudioDeviceInfo> d = group_devices(capture, playback);
    CHECK(d.size() == 3);
    if (d.size() != 3) return;
    CHECK((d[0] == api::AudioDeviceInfo{"UMC1820 Pro", 2, 1, true}));
    CHECK((d[1] == api::AudioDeviceInfo{"Built-in Audio Pro", 1, 0, false}));
    CHECK((d[2] == api::AudioDeviceInfo{"HDMI Out", 0, 2, false}));
}

// Nothing to open at start (the server at another rate stands in for a
// server or card not there yet): the engine carries on with no device, says
// why, and opens one when asked.
void starts_with_no_device() {
    Machine m;
    m.rate = 44100;
    SwitchableBackend audio(m.factory());
    Counter session;
    std::string error;
    CHECK(!audio.open(config(""), session, error));
    CHECK(!audio.activate(error));
    CHECK(!audio.has_backend());
    CHECK(!audio.fatal() && audio.xruns() == 0 && audio.buffer_frames() == 0);
    CHECK(audio.connected_input_count() == 0 && audio.capture_device().empty());
    api::AudioDeviceReport r = audio.report();
    CHECK(r.state == api::AudioDeviceState::None);
    CHECK(mentions(r.reason, "44100"));
    CHECK(r.devices.size() == 2);

    m.rate = 48000;
    std::string why;
    CHECK(audio.switch_to("UMC1820 Pro", why));
    CHECK(why.empty());
    CHECK(audio.has_backend() && audio.in_use() == "UMC1820 Pro");
    CHECK(audio.connected_input_count() == 4);
    m.made.back()->fake_.run_blocks(3);
    CHECK(session.calls == 3);
    r = audio.report();
    CHECK(r.state == api::AudioDeviceState::Running && r.current == "UMC1820 Pro");
    CHECK(r.reason.empty() && r.refused.empty() && r.sample_rate == 48000);
    // ADR-0265: one name per opened output, the device's own.
    CHECK(r.output_names.size() == 2 && !r.output_names[0].empty() && !r.output_names[1].empty());
}

// The device's playback ports name the engine's outputs in channel order,
// without the client prefix; past its ports, or with no device, "".
void outputs_take_the_device_names() {
    const std::vector<backend::PortInfo> playback = {
        {"UMC1820 Pro", "UMC1820 Pro:playback_AUX1", 1, true},
        {"UMC1820 Pro", "UMC1820 Pro:playback_AUX0", 0, true},
        {"HDMI Out", "HDMI Out:playback_FL", 0, false},
    };
    const std::vector<std::string> umc = output_names_of(playback, "UMC1820 Pro", 3);
    CHECK((umc == std::vector<std::string>{"playback_AUX0", "playback_AUX1", ""}));
    CHECK((output_names_of(playback, "", 2) == std::vector<std::string>{"", ""}));
    const std::vector<backend::PortInfo> one(playback.begin(), playback.begin() + 2);
    CHECK((output_names_of(one, "UMC1820 Pro capture", 2) ==
           std::vector<std::string>{"playback_AUX0", "playback_AUX1"}));
}

// The wiring layer's retry each housekeeping period: quiet while nothing
// will open, and the stream comes up once the server does.
void retried_until_the_server_comes() {
    Machine m;
    m.rate = 44100;
    SwitchableBackend audio(m.factory());
    Counter session;
    std::string error, why;
    CHECK(!audio.open(config(""), session, error));
    CHECK(!audio.try_open("UMC404", why) && mentions(why, "not connected"));
    CHECK(!audio.try_open("", why) && mentions(why, "would not open"));
    CHECK(!audio.has_backend());
    CHECK(audio.report().refused.empty());
    m.rate = 48000;
    CHECK(audio.try_open("", why));
    // The default policy: the one USB interface.
    CHECK(audio.in_use() == "UMC1820 Pro");
    CHECK(audio.try_open("Built-in Audio Pro", why) && audio.in_use() == "UMC1820 Pro");
    m.made.back()->fake_.run_blocks(1);
    CHECK(session.calls == 1);
}

void switch_while_running() {
    Machine m;
    SwitchableBackend audio(m.factory());
    Counter session;
    std::string error;
    CHECK(audio.open(config("UMC1820 Pro"), session, error) && audio.activate(error));
    CHECK(audio.connect_inputs_in_order() == 4);
    Refusing* const first = m.made.back();
    first->fake_.run_blocks(5);
    CHECK(session.calls == 5);

    std::string why;
    CHECK(audio.switch_to("Built-in Audio Pro", why));
    Refusing* const second = m.made.back();
    CHECK(second != first);
    // The old stream is stopped: none of its periods reach the session.
    CHECK(first->fake_.run_blocks(5) == 0);
    CHECK(session.calls == 5);
    second->fake_.run_blocks(2);
    CHECK(session.calls == 7);
    CHECK(audio.in_use() == "Built-in Audio Pro");
    // Two inputs on onboard audio: the rest of the four record nothing.
    CHECK(audio.connected_input_count() == 2);
    CHECK(audio.retired() == 1);
    const api::AudioDeviceReport r = audio.report();
    CHECK(r.state == api::AudioDeviceState::Running && r.current == "Built-in Audio Pro");

    // The device already in use: nothing stops.
    CHECK(audio.switch_to("Built-in Audio Pro", why));
    CHECK(m.made.back() == second);
    CHECK(audio.retired() == 1);
    audio.deactivate();
}

void refused_switch_keeps_the_device() {
    Machine m;
    FakeBackend::Device hdmi{"HDMI Out", 0, 2, false, 0};
    m.devices.push_back(hdmi);
    m.refused = "Built-in Audio Pro";
    SwitchableBackend audio(m.factory());
    Counter session;
    std::string error;
    CHECK(audio.open(config("UMC1820 Pro"), session, error) && audio.activate(error));
    audio.connect_inputs_in_order();
    Refusing* const first = m.made.back();

    // Not there: refused before anything stops.
    std::string why;
    CHECK(!audio.switch_to("UMC404", why));
    CHECK(mentions(why, "not connected"));
    CHECK(audio.retired() == 0 && audio.in_use() == "UMC1820 Pro");
    first->fake_.run_blocks(2);
    CHECK(session.calls == 2);
    CHECK(audio.report().refused == why);

    // Nothing to record from.
    CHECK(!audio.switch_to("HDMI Out", why));
    CHECK(mentions(why, "no inputs"));
    CHECK(audio.retired() == 0);

    // Present but will not open: the old device is opened again.
    CHECK(!audio.switch_to("Built-in Audio Pro", why));
    CHECK(mentions(why, "would not open") && mentions(why, "busy"));
    CHECK(mentions(why, "\"UMC1820 Pro\" is in use again"));
    CHECK(audio.in_use() == "UMC1820 Pro");
    CHECK(audio.connected_input_count() == 4);
    m.made.back()->fake_.run_blocks(3);
    CHECK(session.calls == 5);
    api::AudioDeviceReport r = audio.report();
    CHECK(r.state == api::AudioDeviceState::Running && r.refused == why);

    // A switch that moves clears the held refusal.
    m.refused.clear();
    CHECK(audio.switch_to("Built-in Audio Pro", why));
    r = audio.report();
    CHECK(r.refused.empty() && r.current == "Built-in Audio Pro");
}

// --- the control server ---

class FakeSwitch final : public AudioDeviceSwitch {
public:
    api::AudioDeviceReport report() override {
        api::AudioDeviceReport r;
        r.sample_rate = 48000;
        ++reports;
        {
            // The test thread fills it while the control thread asks.
            std::lock_guard<std::mutex> lock(listed_mutex);
            r.devices = listed;
        }
        r.refused = refused;
        if (current.empty()) {
            r.reason = r.devices.empty() ? "no audio device is connected"
                                         : "no audio device is chosen; pick one to record from";
        } else {
            r.state = api::AudioDeviceState::Running;
            r.current = current;
            r.buffer_frames = 128;
        }
        return r;
    }
    std::string in_use() const override { return current; }
    bool switch_to(const std::string& device, std::string& why) override {
        ++switches;
        if (device == "Built-in Audio Pro") {
            why = "\"Built-in Audio Pro\" would not open: busy";
            refused = why;
            return false;
        }
        current = device;
        refused.clear();
        return true;
    }
    void list(std::vector<api::AudioDeviceInfo> devices) {
        std::lock_guard<std::mutex> lock(listed_mutex);
        listed = std::move(devices);
    }
    std::atomic<int> reports{0};
    std::mutex listed_mutex;
    std::vector<api::AudioDeviceInfo> listed{{"UMC1820 Pro", 18, 20, true},
                                             {"Built-in Audio Pro", 2, 2, false}};
    std::string current;
    std::string refused;
    int switches = 0;
};

fs::path fresh(const char* what) {
    const fs::path p = fs::temp_directory_path() / (std::string("sonora_test_audio_device_") + what);
    std::error_code ec;
    fs::remove_all(p, ec);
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

bool latest_devices(const api::Inbox& in, api::AudioDeviceReport& out) {
    bool found = false;
    for (const api::EngineEvent& e : in.events) {
        std::string why;
        if (e.kind == api::EventKind::AudioDevices && api::from_event(e, out, why)) found = true;
    }
    return found;
}

const api::CommandReply* reply(const api::Inbox& in, uint64_t seq) {
    for (const api::CommandReply& r : in.replies) {
        if (r.seq == seq) return &r;
    }
    return nullptr;
}

void the_server_lists_and_selects() {
    const fs::path dir = fresh("server");
    SessionConfig cfg;
    cfg.dir = (dir / "session").string();
    cfg.track_count = 2;
    Session session(cfg);
    session.create_dirs();
    api::EngineSettings running;
    EngineSettingsFile store((dir / "engine-settings.conf").string(), running, running);
    FakeSwitch devices;
    std::vector<std::string> told;

    EngineControlServer::Options opts;
    opts.settings = &store;
    opts.devices = &devices;
    opts.device_switched = [&told, &store](const std::string& device) {
        told.push_back(device);
        store.use_device(device);
    };
    InProcessEngine engine(session, nullptr, opts);
    std::string error;
    CHECK(engine.connect(error));
    const std::vector<std::string>& caps = engine.hello().capabilities;
    CHECK(std::find(caps.begin(), caps.end(), api::kCapabilityAudioDevice) != caps.end());

    // Standing from the start: no device, and why.
    api::Inbox in;
    api::AudioDeviceReport r;
    CHECK(until(engine, in, [&]() { return latest_devices(in, r); }));
    CHECK(r.state == api::AudioDeviceState::None && mentions(r.reason, "no audio device"));

    in.clear();
    uint64_t seq = engine.send(api::list_audio_devices_request());
    CHECK(until(engine, in, [&]() { return reply(in, seq) != nullptr && latest_devices(in, r); }));
    CHECK(reply(in, seq)->result == DispatchResult::Ok);
    CHECK(r.devices.size() == 2);

    in.clear();
    seq = engine.send(api::select_audio_device_request("UMC1820 Pro"));
    CHECK(until(engine, in, [&]() {
        return reply(in, seq) != nullptr && latest_devices(in, r) && !in.settings.empty();
    }));
    CHECK(reply(in, seq)->result == DispatchResult::Ok);
    CHECK(r.state == api::AudioDeviceState::Running && r.current == "UMC1820 Pro");
    CHECK(told.size() == 1 && told[0] == "UMC1820 Pro");
    // Kept for the next start, and in use now: no restart pending.
    CHECK(store.held().device_id == "UMC1820 Pro");
    CHECK(!in.settings.empty() && in.settings.back().seq == 0);
    CHECK(!in.settings.empty() && in.settings.back().settings.device_id == "UMC1820 Pro");
    CHECK(!in.settings.empty() && (in.settings.back().pending & api::kSettingsPendingRestart) == 0);

    // Refused: the reply and the standing event both say why; nothing kept.
    in.clear();
    seq = engine.send(api::select_audio_device_request("Built-in Audio Pro"));
    CHECK(until(engine, in, [&]() { return reply(in, seq) != nullptr && latest_devices(in, r); }));
    CHECK(reply(in, seq)->result != DispatchResult::Ok);
    CHECK(mentions(reply(in, seq)->message, "busy"));
    CHECK(mentions(r.refused, "busy") && r.current == "UMC1820 Pro");
    CHECK(told.size() == 1 && store.held().device_id == "UMC1820 Pro");
    engine.shutdown();

    // A server with no switch refuses both in words.
    {
        SessionConfig bare_cfg = cfg;
        bare_cfg.dir = (dir / "bare").string();
        Session bare_session(bare_cfg);
        bare_session.create_dirs();
        InProcessEngine other(bare_session, nullptr, EngineControlServer::Options{});
        CHECK(other.connect(error));
        const std::vector<std::string>& none = other.hello().capabilities;
        CHECK(std::find(none.begin(), none.end(), api::kCapabilityAudioDevice) == none.end());
        api::Inbox o;
        const uint64_t s = other.send(api::select_audio_device_request("UMC1820 Pro"));
        CHECK(until(other, o, [&]() { return reply(o, s) != nullptr; }));
        CHECK(reply(o, s)->result != DispatchResult::Ok && mentions(reply(o, s)->message, "cannot"));
        other.shutdown();
    }
    std::error_code ec;
    fs::remove_all(dir, ec);
}

// A sound server that comes up after the engine: no device in use, and the
// list empty at the start, then filled. The server says so on its own, with
// no Refresh, so the interface's Preferences can fill and open; and says
// nothing again while nothing changed.
void a_late_list_is_announced() {
    const fs::path dir = fresh("late_list");
    SessionConfig cfg;
    cfg.dir = (dir / "session").string();
    cfg.track_count = 2;
    Session session(cfg);
    session.create_dirs();
    FakeSwitch devices;
    devices.list({});

    EngineControlServer::Options opts;
    opts.devices = &devices;
    opts.housekeeping_period_ns = 1'000'000;
    InProcessEngine engine(session, nullptr, opts);
    std::string error;
    CHECK(engine.connect(error));

    api::Inbox in;
    api::AudioDeviceReport r;
    CHECK(until(engine, in, [&]() { return latest_devices(in, r); }));
    CHECK(r.state == api::AudioDeviceState::None && r.devices.empty());

    // The server looked again a few times, found the same: nothing said.
    in.clear();
    const int looked = devices.reports.load();
    CHECK(until(engine, in, [&]() { return devices.reports.load() >= looked + 5; }));
    engine.poll(in);
    CHECK(!latest_devices(in, r));

    devices.list({{"UMC1820 Pro", 18, 20, true}});
    in.clear();
    CHECK(until(engine, in, [&]() { return latest_devices(in, r); }));
    CHECK(r.state == api::AudioDeviceState::None && r.devices.size() == 1);
    CHECK(mentions(r.reason, "pick one"));
    engine.shutdown();
    std::error_code ec;
    fs::remove_all(dir, ec);
}

}  // namespace

// Every open connects the outputs to the device's playback channels in
// order: the start, a device change, and the restart in place after a rate
// switch, which opens a fresh backend the same way. Found on the owner's
// UMC1820: the inputs were patched and the outputs never were.
void outputs_follow_the_device() {
    Machine m;
    SwitchableBackend audio(m.factory());
    Counter session;
    std::string error, why;
    CHECK(audio.open(config(""), session, error) && audio.activate(error));
    // At start the engine's housekeeping asks (engine/app connect_outputs()).
    CHECK(audio.connected_output_count() == 0);
    CHECK(audio.connect_outputs_in_order() == 2);
    CHECK(audio.connected_output_count() == 2);
    CHECK(m.made.back()->fake_.output_link(0) == "UMC1820 Pro:playback_AUX0");
    CHECK(m.made.back()->fake_.output_link(1) == "UMC1820 Pro:playback_AUX1");
    CHECK(audio.switch_to("Built-in Audio Pro", why));
    CHECK(audio.connected_output_count() == 2);
    CHECK(m.made.back()->fake_.output_link(0).rfind("Built-in Audio Pro:", 0) == 0);
    CHECK(audio.switch_to("UMC1820 Pro", why));
    CHECK(audio.connected_output_count() == 2);
    CHECK(m.made.back()->fake_.output_link(1) == "UMC1820 Pro:playback_AUX1");
}

int main() {
    devices_are_grouped();
    outputs_take_the_device_names();
    starts_with_no_device();
    retried_until_the_server_comes();
    switch_while_running();
    refused_switch_keeps_the_device();
    the_server_lists_and_selects();
    a_late_list_is_announced();
    outputs_follow_the_device();
    if (failures != 0) {
        std::fprintf(stderr, "%d failure(s)\n", failures);
        return 1;
    }
    std::printf("audio_device_switch: all passed\n");
    return 0;
}
