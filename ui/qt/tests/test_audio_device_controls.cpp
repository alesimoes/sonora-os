// SPDX-License-Identifier: GPL-3.0-or-later
//
// Preferences > Audio device (ADR-0248, protocol 78): the row follows the
// engine's AudioDevices event; the no-device state asks for a choice;
// Refresh and Apply send the engine's commands and nothing else; a refused
// Apply keeps the device in use shown and holds the engine's reason; with
// no "audio.device" engine nothing is sent and the row says why; and
// ControlAdapter hands the event to the row, not to the shell's events. The
// output row (amendment of 2026-12-27) follows AudioOutput the same way.
#include <cstdio>
#include <string>
#include <vector>

#include <QCoreApplication>

#include "audio_device_controls.h"
#include "audio_output_controls.h"
#include "control_adapter.h"
#include "sonora/api/fake_engine.h"

using namespace sonora;
using namespace sonora::ui;

namespace {

int failures = 0;

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++failures;                                                          \
        }                                                                        \
    } while (0)

struct Sent {
    std::string command;
    std::string argument;
};

api::AudioDeviceReport devices(const std::string& current) {
    api::AudioDeviceReport r;
    r.sample_rate = 48000;
    r.devices = {{"UMC1820 Pro", 18, 20, true},
                 {"Built-in Audio Pro", 2, 2, false},
                 {"HDMI Out", 0, 2, false}};
    if (current.empty()) {
        r.reason = "no audio device is chosen; pick one to record from";
    } else {
        r.state = api::AudioDeviceState::Running;
        r.current = current;
        r.buffer_frames = 128;
    }
    return r;
}

void no_device_then_apply() {
    AudioDeviceControls row;
    std::vector<Sent> sent;
    bool capable = true;
    row.set_link(
        [&sent](const std::string& c, const std::string& a) {
            sent.push_back({c, a});
            return uint64_t{sent.size()};
        },
        [&capable]() { return capable; });
    CHECK(!row.reported() && !row.canApply());
    CHECK(row.stateText().contains(QStringLiteral("Waiting")));

    row.on_report(devices(""));
    CHECK(row.reported() && row.noDevice() && row.needsChoice());
    CHECK(row.stateText().startsWith(QStringLiteral("No audio device: ")));
    CHECK(row.devices().size() == 3);
    CHECK(row.devices()[0] == QStringLiteral("UMC1820 Pro  (18 in / 20 out, USB)"));
    CHECK(row.currentIndex() == -1 && !row.canApply());

    // Refresh asks the engine to look again.
    CHECK(row.refresh());
    CHECK(sent.size() == 1 && sent[0].command == "audio.device.list" && sent[0].argument.empty());

    // A device with no inputs is not offered as the one to record from.
    row.choose(2);
    CHECK(!row.canApply() && !row.apply());
    row.choose(0);
    CHECK(row.canApply());
    CHECK(row.apply());
    CHECK(sent.size() == 2 && sent[1].command == "audio.device.select" &&
          sent[1].argument == "UMC1820 Pro");
    // Nothing shown moves until the engine says so.
    CHECK(row.noDevice());

    row.on_report(devices("UMC1820 Pro"));
    CHECK(!row.noDevice() && !row.needsChoice());
    CHECK(row.current() == QStringLiteral("UMC1820 Pro"));
    CHECK(row.currentIndex() == 0 && row.selectedIndex() == 0 && !row.canApply());
    CHECK(row.stateText() == QStringLiteral("UMC1820 Pro, 48000 Hz, 128 frames"));
    CHECK(row.refusal().isEmpty());
}

void refusal_is_held() {
    AudioDeviceControls row;
    std::vector<Sent> sent;
    row.set_link(
        [&sent](const std::string& c, const std::string& a) {
            sent.push_back({c, a});
            return uint64_t{sent.size()};
        },
        []() { return true; });
    row.on_report(devices("UMC1820 Pro"));
    row.choose(1);
    CHECK(row.apply());
    api::AudioDeviceReport refused = devices("UMC1820 Pro");
    refused.refused = "\"Built-in Audio Pro\" would not open: busy; \"UMC1820 Pro\" is in use again";
    row.on_report(refused);
    CHECK(row.current() == QStringLiteral("UMC1820 Pro"));
    CHECK(row.refusal().contains(QStringLiteral("busy")));
    // Held across a Refresh's report: the engine keeps it until a move.
    row.on_report(refused);
    CHECK(row.refusal().contains(QStringLiteral("busy")));
    // The next choice puts it away.
    row.choose(1);
    CHECK(row.apply());
    CHECK(row.refusal().isEmpty());
}

void no_engine_path() {
    AudioDeviceControls row;
    std::vector<Sent> sent;
    row.set_link(
        [&sent](const std::string& c, const std::string& a) {
            sent.push_back({c, a});
            return uint64_t{1};
        },
        []() { return false; });
    CHECK(!row.available());
    CHECK(!row.refresh());
    CHECK(sent.empty());
    CHECK(row.refusal().contains(QStringLiteral("cannot")));

    AudioDeviceControls lost;
    lost.set_link([](const std::string&, const std::string&) { return uint64_t{0}; },
                  []() { return true; });
    lost.on_report(devices(""));
    lost.choose(0);
    CHECK(!lost.apply());
    CHECK(lost.refusal().contains(QStringLiteral("could not be asked")));
}

// The same device back after it was lost is no pick; another one is.
void a_device_back_is_not_a_switch() {
    AudioDeviceControls row;
    int switched = 0;
    QObject::connect(&row, &AudioDeviceControls::deviceSwitched, &row, [&switched]() { ++switched; });
    row.on_report(devices("UMC1820 Pro"));
    row.on_report(devices(""));
    row.on_report(devices("UMC1820 Pro"));
    CHECK(switched == 0);
    row.on_report(devices("Built-in Audio Pro"));
    CHECK(switched == 1);
}

void the_output_row() {
    AudioOutputControls row;
    std::vector<Sent> sent;
    bool capable = true;
    row.set_link(
        [&sent](const std::string& c, const std::string& a) {
            sent.push_back({c, a});
            return uint64_t{sent.size()};
        },
        [&capable]() { return capable; });
    api::AudioDeviceReport list = devices("UMC1820 Pro");
    list.devices.push_back({"USB Mic", 1, 0, true});
    row.on_devices(list);
    row.on_report({"", "UMC1820 Pro", ""});
    // The two that name no device first; one with no outputs is not offered.
    CHECK(row.choices().size() == 5 && row.chosenIndex() == 0 && !row.waiting());
    CHECK(row.choices()[0].startsWith(QStringLiteral("Automatic")));
    CHECK(row.choices()[4] == QStringLiteral("HDMI Out"));
    CHECK(row.stateText() == QStringLiteral("Playing through UMC1820 Pro"));

    CHECK(row.pick(4));
    CHECK(sent.size() == 1 && sent[0].command == "audio.output.select" &&
          sent[0].argument == "HDMI Out");
    // Nothing shown moves until the engine says so.
    CHECK(row.chosenIndex() == 0);
    row.on_report({"HDMI Out", "HDMI Out", ""});
    CHECK(row.chosenIndex() == 4 && !row.waiting());

    // Away: still the choice, and the row says what plays meanwhile.
    list.devices.erase(list.devices.begin() + 2);
    row.on_devices(list);
    row.on_report({"HDMI Out", "UMC1820 Pro", ""});
    CHECK(row.waiting() && row.chosenIndex() == 4);
    CHECK(row.choices()[4].contains(QStringLiteral("not connected")));
    CHECK(row.stateText().contains(QStringLiteral("playing through UMC1820 Pro")));

    CHECK(row.pick(0) && sent.size() == 2 && sent[1].argument.empty());
    row.on_report({"HDMI Out", "UMC1820 Pro", "a take is recording"});
    CHECK(row.refusal().contains(QStringLiteral("take")));
    CHECK(!row.pick(9) && sent.size() == 2);
    // Following the desktop is a choice of its own, never "away".
    CHECK(row.pick(1) && sent.size() == 3 && sent[2].argument == "@system");
    row.on_report({"@system", "Built-in Audio Pro", ""});
    CHECK(row.chosenIndex() == 1 && row.choices().size() == 4 && !row.waiting());
    CHECK(row.stateText() == QStringLiteral("Playing through Built-in Audio Pro"));
    capable = false;
    CHECK(!row.pick(0) && sent.size() == 3 && row.refusal().contains(QStringLiteral("cannot")));
}

// FakeEngine, with AudioDevices events waiting for the next poll as on a
// socket.
class DeviceEngine final : public api::EngineControl {
public:
    bool connect(std::string& error) override { return engine_.connect(error); }
    const api::Hello& hello() const override { return engine_.hello(); }
    uint64_t send(const api::CommandRequest& r) override { return engine_.send(r); }
    uint64_t send(const api::ParameterChange& c) override { return engine_.send(c); }
    uint64_t send(const api::PluginParameterChange& c) override { return engine_.send(c); }
    uint64_t submit(const api::ModelRequest& r) override { return engine_.submit(r); }
    api::StateView& state() override { return engine_.state(); }
    void poll(api::Inbox& inbox) override {
        engine_.poll(inbox);
        for (const auto& e : waiting_) inbox.events.push_back(e);
        waiting_.clear();
    }
    void announce(const api::AudioDeviceReport& r) { waiting_.push_back(api::to_event(r)); }
    void announce(const api::AudioOutputReport& r) { waiting_.push_back(api::to_event(r)); }

private:
    api::testing::FakeEngine engine_;
    std::vector<api::EngineEvent> waiting_;
};

void the_adapter_routes_the_event() {
    DeviceEngine backend;
    ControlAdapter adapter(backend);
    std::string error;
    CHECK(adapter.connect(error));
    std::vector<api::EngineEvent> told;
    adapter.setDeviceSink([&told](const api::EngineEvent& e) { told.push_back(e); });
    backend.announce(devices("UMC1820 Pro"));
    std::vector<CommandOutcome> replies;
    adapter.poll(replies);
    CHECK(told.size() == 1);
    api::AudioDeviceReport r;
    std::string why;
    CHECK(!told.empty() && api::from_event(told[0], r, why) && r.current == "UMC1820 Pro");
    backend.announce(api::AudioOutputReport{"UMC1820 Pro", "UMC1820 Pro", ""});
    adapter.poll(replies);
    api::AudioOutputReport out;
    CHECK(told.size() == 2 && api::from_event(told[1], out, why) && out.chosen == "UMC1820 Pro");
    std::vector<EngineEvent> shell;
    adapter.take_events(shell);
    for (const EngineEvent& e : shell) CHECK(e.text.find("UMC1820 Pro") == std::string::npos);
}

}  // namespace

int main(int argc, char** argv) {
    QCoreApplication app(argc, argv);
    no_device_then_apply();
    refusal_is_held();
    no_engine_path();
    a_device_back_is_not_a_switch();
    the_output_row();
    the_adapter_routes_the_event();
    if (failures != 0) {
        std::fprintf(stderr, "%d failure(s)\n", failures);
        return 1;
    }
    std::printf("ui_audio_devices: all passed\n");
    return 0;
}
