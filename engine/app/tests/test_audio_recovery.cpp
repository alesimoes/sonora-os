// SPDX-License-Identifier: GPL-3.0-or-later
//
// A stream that stopped is set aside and opened again on the same device
// (ADR-0248, amendment of 2026-12-27), never on the laptop's microphone
// while the interface is still coming back.
#include <cstdio>
#include <memory>
#include <string>

#include "sonora/audio_recovery.h"
#include "sonora/fake_backend.h"
#include "sonora/playback_device.h"
#include "sonora/switchable_backend.h"

#define CHECK(cond)                                                      \
    do {                                                                 \
        if (!(cond)) {                                                   \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, \
                         #cond);                                         \
            return 1;                                                    \
        }                                                                \
    } while (0)

namespace {

using namespace sonora;

class Silent final : public backend::ProcessCallback {
public:
    void process(const backend::AudioBlock&) noexcept override {}
};

struct Machine {
    bool interface_present = true;
    uint32_t quantum = 128;
    FakeBackend* newest = nullptr;

    SwitchableBackend::Factory factory() {
        return [this]() -> std::unique_ptr<backend::AudioBackend> {
            FakeBackend::Config cfg;
            cfg.devices = {FakeBackend::onboard()};
            if (interface_present) cfg.devices.push_back(FakeBackend::umc1820());
            cfg.quantum = quantum;
            cfg.mode = FakeBackend::Mode::Synchronous;
            auto b = std::make_unique<FakeBackend>(cfg);
            newest = b.get();
            return b;
        };
    }
};

int test_lost_and_found() {
    Machine m;
    SwitchableBackend audio(m.factory());
    AudioRecovery recovery(audio);
    Silent session;
    std::string error, why, device;
    bool stay = false;
    // The default policy found the interface: no device is named.
    CHECK(audio.open({"sonora", 2, 2, 48000, ""}, session, error) && audio.activate(error));
    audio.connect_inputs_in_order();
    CHECK(audio.in_use() == "UMC1820 Pro");
    CHECK(!recovery.let_go(device) && device.empty());
    CHECK(recovery.found(stay).empty());
    CHECK(m.newest->run_blocks(1) == 1);

    m.newest->inject_server_loss();
    CHECK(audio.fatal());
    // What the housekeeping met before: a dead stream passes for an open one.
    CHECK(audio.try_open("", why));
    CHECK(recovery.let_go(device));
    CHECK(!audio.fatal() && !audio.has_backend());
    CHECK(device == "UMC1820 Pro");

    // Awake, the interface not back yet: nothing opens in its place.
    m.interface_present = false;
    CHECK(!audio.try_open(device, why));
    CHECK(recovery.found(stay).empty());
    m.interface_present = true;
    CHECK(audio.try_open(device, why) && audio.in_use() == "UMC1820 Pro");
    // Open, but no period yet: its buffer is not known, so nothing is said.
    CHECK(recovery.found(stay).empty() && !stay);
    CHECK(m.newest->run_blocks(1) == 1);
    const std::string said = recovery.found(stay);
    CHECK(said.find("UMC1820 Pro") != std::string::npos && !stay);
    CHECK(recovery.found(stay).empty());

    // Back with another buffer: said, and it stays on screen.
    m.newest->inject_server_loss();
    CHECK(recovery.let_go(device));
    m.quantum = 256;
    CHECK(audio.try_open(device, why));
    CHECK(m.newest->run_blocks(1) == 1);
    CHECK(recovery.found(stay).find("256") != std::string::npos && stay);
    return 0;
}

// A laptop with no interface, playing through headphones that pipewire-jack
// names "<description>-<server id>": the id is new after every reconnect.
struct Laptop {
    std::string headphones = "WH-1000XM5-320";
    std::string system_output = headphones;
    FakeBackend* newest = nullptr;

    SwitchableBackend::Factory factory() {
        return [this]() -> std::unique_ptr<backend::AudioBackend> {
            FakeBackend::Config cfg;
            cfg.devices = {FakeBackend::onboard(), {headphones, 0, 2, false}};
            cfg.mode = FakeBackend::Mode::Synchronous;
            auto b = std::make_unique<FakeBackend>(cfg);
            b->set_system_output(system_output);
            newest = b.get();
            return b;
        };
    }
};

// Suspends and wakes: the server is lost, the stream set aside and reopened.
int suspend_and_wake(Laptop& m, SwitchableBackend& audio, AudioRecovery& recovery) {
    std::string why, device;
    FakeBackend* const before = m.newest;
    before->inject_server_loss();
    CHECK(audio.fatal() && recovery.let_go(device));
    // The dead client must not keep the engine's name on the server.
    CHECK(!before->holds_server());
    CHECK(audio.try_open(device, why));
    CHECK(m.newest != before && m.newest->holds_server());
    CHECK(m.newest->run_blocks(1) == 1);
    return 0;
}

int test_wakes_and_follows_the_default_output() {
    Laptop m;
    SwitchableBackend audio(m.factory());
    AudioRecovery recovery(audio);
    Silent session;
    std::string error;
    CHECK(audio.open({"sonora", 2, 2, 48000, "", backend::kFollowSystemOutput}, session, error) &&
          audio.activate(error));
    audio.connect_inputs_in_order();
    audio.connect_outputs_in_order();
    CHECK(audio.playback_device() == "WH-1000XM5-320");
    // The headphones were off when the laptop woke.
    m.system_output = "Built-in Audio Pro";
    if (suspend_and_wake(m, audio, recovery) != 0) return 1;
    CHECK(audio.playback_device() == "Built-in Audio Pro");
    // And the desktop's output changes while the engine runs.
    m.newest->set_system_output("WH-1000XM5-320");
    CHECK(audio.return_to_output() && audio.playback_device() == "WH-1000XM5-320");
    return 0;
}

int test_chosen_headphones_come_back_renumbered() {
    Laptop m;
    m.system_output = "Built-in Audio Pro";
    SwitchableBackend audio(m.factory());
    AudioRecovery recovery(audio);
    Silent session;
    std::string error, why;
    CHECK(audio.open({"sonora", 2, 2, 48000, ""}, session, error) && audio.activate(error));
    CHECK(audio.choose_output("WH-1000XM5-320", why));
    m.headphones = "WH-1000XM5-351";
    if (suspend_and_wake(m, audio, recovery) != 0) return 1;
    CHECK(audio.playback_device() == "WH-1000XM5-351");
    // The report names it as it is called now, or the interface says the
    // choice is not in use.
    CHECK(audio.output_report().chosen == "WH-1000XM5-351");

    // Two that differ only in the number: neither is taken for a third.
    const std::vector<backend::PortInfo> two = {{"A-1", "A-1:l", 0}, {"A-2", "A-2:l", 0}, {"B", "B:l", 0}};
    std::vector<backend::PortInfo> all = two;
    all.back().system_default = true;
    CHECK(backend::select_playback(all, "A-3", "").front().device == "B");
    return 0;
}

// Saved while the headphones had no id, and they came back with one.
int test_a_saved_name_without_an_id_finds_the_numbered_device() {
    std::vector<backend::PortInfo> all = {{"A-1", "A-1:l", 0}, {"B", "B:l", 0}};
    all.back().system_default = true;
    CHECK(backend::select_playback(all, "A", "").front().device == "A-1");
    all.push_back({"A-2", "A-2:l", 0});
    CHECK(backend::select_playback(all, "A", "").front().device == "B");
    return 0;
}

}  // namespace

int main() {
    if (test_lost_and_found() != 0) return 1;
    int failed = test_wakes_and_follows_the_default_output();
    failed += test_chosen_headphones_come_back_renumbered();
    failed += test_a_saved_name_without_an_id_finds_the_numbered_device();
    if (failed != 0) return 1;
    std::printf("test_audio_recovery: ok\n");
    return 0;
}
