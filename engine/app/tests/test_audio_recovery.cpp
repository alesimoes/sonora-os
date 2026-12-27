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

}  // namespace

int main() {
    if (test_lost_and_found() != 0) return 1;
    std::printf("test_audio_recovery: ok\n");
    return 0;
}
