// SPDX-License-Identifier: GPL-3.0-or-later
// AlsaDeviceSet on fake cards (plan drivers.multi_interface S5): units named
// by their unit key, never by probe order; a set refused whole, naming the
// interface, when one card runs another rate or period; each interface on
// its own thread, the master calling the engine and a follower handing its
// period to its stream, both directions carried; a follower's xrun and
// unplug counted against it alone; the master's unplug fatal. Real threads,
// gated on each other's progress; no assertion reads the clock.
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <map>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "fake_alsa.h"
#include "sonora/alsa_device_set.h"

namespace {

int failures = 0;
#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++failures;                                                          \
        }                                                                        \
    } while (0)

using sonora::AlsaDeviceSet;
using sonora::alsa::CardInfo;
using sonora::alsa::FakeDuplex;
using sonora::alsa::FakeState;
using sonora::backend::AudioBlock;
using sonora::backend::DeviceSetConfig;
using sonora::backend::DeviceState;
using sonora::backend::DeviceStream;
using sonora::backend::ProcessCallback;

constexpr uint32_t kPeriod = 128;

CardInfo usb_card(int index, const std::string& id, uint32_t in = 18, uint32_t out = 20) {
    CardInfo c = sonora::alsa::fake_umc1820();
    c.index = index;
    c.id = id;
    c.capture_channels = in;
    c.playback_channels = out;
    c.capture_pcm = c.playback_pcm = "hw:CARD=" + id + ",DEV=0";
    return c;
}

// Each card with a state of its own, so one can be unplugged alone.
struct Unit {
    CardInfo card;
    std::shared_ptr<FakeState> state;
};

class RoutingDuplex final : public sonora::alsa::Duplex {
public:
    explicit RoutingDuplex(const std::vector<Unit>& units) : units_(units) {}
    bool open(const sonora::alsa::DuplexRequest& r, sonora::alsa::DuplexInfo& info,
              std::string& error) override {
        for (const Unit& u : units_) {
            if (u.card.capture_pcm == r.capture_pcm) inner_ = std::make_unique<FakeDuplex>(u.state);
        }
        if (!inner_) {
            error = "no such card";
            return false;
        }
        return inner_->open(r, info, error);
    }
    bool start(std::string& e) override { return inner_->start(e); }
    sonora::alsa::Status begin(int t, sonora::alsa::Cycle& c) noexcept override { return inner_->begin(t, c); }
    sonora::alsa::Status commit() noexcept override { return inner_->commit(); }
    bool recover() noexcept override { return inner_->recover(); }

private:
    const std::vector<Unit>& units_;
    std::unique_ptr<FakeDuplex> inner_;
};

class MultiFake final : public sonora::alsa::System {
public:
    explicit MultiFake(std::vector<Unit>& units) : units_(units) {}
    std::vector<CardInfo> cards() override {
        std::vector<CardInfo> out;
        for (const Unit& u : units_) {
            if (!u.state->unplugged) out.push_back(u.card);
        }
        return out;
    }
    std::unique_ptr<sonora::alsa::Duplex> make_duplex() override {
        return std::make_unique<RoutingDuplex>(units_);
    }

private:
    std::vector<Unit>& units_;
};

std::shared_ptr<FakeState> fast_state() {
    auto s = std::make_shared<FakeState>();
    s->pace = 0.05;   // twenty times real time: the loop that ships, sooner
    return s;
}

// The unit key the set is told for each card id: serial-like, not the id.
std::string key_of(const CardInfo& c) {
    static const std::map<std::string, std::string> keys = {
        {"UMC1820", "serial-b@1-4:1.0"}, {"UMC1820_1", "serial-a@1-3:1.0"}, {"PCH", "pci-0000:00:1f.3"}};
    const auto it = keys.find(c.id);
    if (it != keys.end()) return it->second;
    if (c.id.rfind("dup", 0) == 0) return "same-key";
    if (c.id == "nokey") return "";
    return "key-" + c.id;
}

std::unique_ptr<AlsaDeviceSet> make_set(std::vector<Unit>& units, uint32_t period = kPeriod) {
    AlsaDeviceSet::Options o;
    o.period_frames = period;
    o.rt_priority = 0;   // a test never asks for SCHED_FIFO
    return std::make_unique<AlsaDeviceSet>(o, std::make_unique<MultiFake>(units), key_of);
}

// Waits on observable progress, bounded by turns, never by a reading of time.
template <typename Pred>
bool wait_for(Pred pred) {
    for (int turn = 0; turn < 200000; ++turn) {
        if (pred()) return true;
        std::this_thread::sleep_for(std::chrono::microseconds(100));
    }
    return pred();
}

// Channel 2's tone through the 24-bit card format and back.
bool near_tone(float v) { return std::fabs(v - sonora::alsa::fake_tone(2)) < 1e-5f; }

class Master final : public ProcessCallback {
public:
    void process(const AudioBlock& b) noexcept SONORA_RT override {
        if (b.input_count > 2 && !near_tone(b.inputs[2][0])) wrong_input.store(true);
        for (uint32_t c = 0; c < b.output_count; ++c) {
            for (uint32_t f = 0; f < b.nframes; ++f) b.outputs[c][f] = c == 0 ? 0.5f : 0.0f;
        }
        periods.fetch_add(1);
    }
    std::atomic<uint32_t> periods{0};
    std::atomic<bool> wrong_input{false};
};

class Follower final : public DeviceStream {
public:
    void transfer(const AudioBlock& b) noexcept SONORA_RT override {
        if (b.input_count > 2 && !near_tone(b.inputs[2][0])) wrong_input.store(true);
        if (started_ && b.frame_time != next_) gaps.fetch_add(b.frame_time - next_);
        started_ = true;
        next_ = b.frame_time + b.nframes;
        for (uint32_t c = 0; c < b.output_count; ++c) {
            for (uint32_t f = 0; f < b.nframes; ++f) b.outputs[c][f] = c == 0 ? 0.25f : 0.0f;
        }
        periods.fetch_add(1);
    }
    std::atomic<uint32_t> periods{0};
    std::atomic<uint64_t> gaps{0};
    std::atomic<bool> wrong_input{false};

private:
    bool started_ = false;
    uint64_t next_ = 0;
};

float played_channel0(FakeState& s) {
    std::lock_guard<std::mutex> lock(s.mutex);
    if (s.last_playback.empty()) return -1.0f;
    float v = 0.0f;
    float* dst[1] = {&v};
    sonora::alsa::deinterleave(s.format, s.last_playback.data(), s.last_playback_channels, dst, 1, 1);
    return v;
}

DeviceSetConfig two(const std::string& master, const std::string& follower) {
    DeviceSetConfig c;
    c.client_name = "test";
    c.required_rate = 48000;
    c.master.unit_key = master;
    c.followers.push_back({follower});
    return c;
}

void enumerate_by_unit_key() {
    CardInfo slow = usb_card(4, "Slow", 2, 2);
    slow.rates = {44100};
    CardInfo onboard = sonora::alsa::fake_onboard();
    CardInfo nokey = usb_card(5, "nokey");
    std::vector<Unit> units = {{onboard, fast_state()},
                               {usb_card(1, "UMC1820"), fast_state()},
                               {usb_card(2, "UMC1820_1"), fast_state()},
                               {slow, fast_state()},
                               {nokey, fast_state()},
                               {usb_card(6, "dup1"), fast_state()},
                               {usb_card(7, "dup2"), fast_state()}};
    auto set = make_set(units);
    const auto devices = set->enumerate();
    CHECK(devices.size() == 3);   // the onboard, the keyless and both dups left out
    if (devices.size() == 3) {
        CHECK(devices[0].id.unit_key == "key-Slow");
        CHECK(devices[0].sample_rate == 44100);
        // The second card by index is Interface 2, not 1: its key sorts first.
        CHECK(devices[1].id.unit_key == "serial-a@1-3:1.0");
        CHECK(devices[1].display_index == 2);
        CHECK(devices[2].id.unit_key == "serial-b@1-4:1.0");
        CHECK(devices[2].in_channels == 18 && devices[2].out_channels == 20);
        CHECK(devices[2].sample_rate == 48000);
        CHECK(devices[2].reported_in_latency == kPeriod);
    }
    std::vector<Unit> many;
    for (int i = 0; i < 10; ++i) many.push_back({usb_card(i, "u" + std::to_string(i)), fast_state()});
    CHECK(make_set(many)->enumerate().size() == sonora::backend::kMaxDevices);
    CHECK(sonora::printable_unit_key(std::string("ABC\x01" "1-3:1.0")) == "ABC@1-3:1.0");
}

void refusals() {
    CardInfo slow = usb_card(3, "Slow", 2, 2);
    slow.rates = {44100};
    std::vector<Unit> units = {{usb_card(1, "UMC1820"), fast_state()},
                               {usb_card(2, "UMC1820_1"), fast_state()},
                               {slow, fast_state()}};
    Master master;
    Follower follower;
    std::string why;
    {
        auto set = make_set(units);
        CHECK(!set->open(two("serial-a@1-3:1.0", "key-Slow"), master, {&follower}, why));
        CHECK(why.find("44100 Hz, not the session's 48000 Hz") != std::string::npos);
        CHECK(set->device_count() == 0);
    }
    {
        // Granted another period than the master's: refused, nothing left open.
        units[0].state->granted_period = 256;
        auto set = make_set(units);
        CHECK(!set->open(two("serial-a@1-3:1.0", "serial-b@1-4:1.0"), master, {&follower}, why));
        CHECK(why.find("periods") != std::string::npos);
        CHECK(set->device_count() == 0);
        units[0].state->granted_period = 0;
    }
    {
        auto set = make_set(units);
        CHECK(!set->open(two("serial-a@1-3:1.0", "absent"), master, {&follower}, why));
        CHECK(why.find("not present") != std::string::npos);
        DeviceSetConfig nine = two("serial-a@1-3:1.0", "serial-b@1-4:1.0");
        for (int i = 0; i < 7; ++i) nine.followers.push_back({"x" + std::to_string(i)});
        std::vector<DeviceStream*> streams(nine.followers.size(), &follower);
        CHECK(!set->open(nine, master, streams, why));
        CHECK(why.find("at most 8") != std::string::npos);
    }
    {
        units[0].state->open_error = "Device or resource busy";
        auto set = make_set(units);
        CHECK(!set->open(two("serial-a@1-3:1.0", "serial-b@1-4:1.0"), master, {&follower}, why));
        // Slow's key sorts first: the busy unit (serial-b) is Interface 3.
        CHECK(why.find("Interface 3") != std::string::npos);
        CHECK(why.find("busy") != std::string::npos);
        units[0].state->open_error.clear();
    }
}

void runs_both_directions_and_losses() {
    // UMC1820 is serial-b (Interface 2), UMC1820_1 serial-a (Interface 1).
    std::vector<Unit> units = {{usb_card(1, "UMC1820"), fast_state()},
                               {usb_card(2, "UMC1820_1"), fast_state()}};
    FakeState& master_card = *units[1].state;
    FakeState& follower_card = *units[0].state;
    auto set = make_set(units);
    Master master;
    Follower follower;
    std::string why;
    CHECK(set->open(two("serial-a@1-3:1.0", "serial-b@1-4:1.0"), master, {&follower}, why));
    CHECK(set->device_count() == 2);
    CHECK(set->buffer_frames() == 0);
    CHECK(set->card_of(0) == "UMC1820_1");
    CHECK(set->activate(why));
    CHECK(set->buffer_frames() == kPeriod);
    CHECK(wait_for([&] { return master.periods.load() >= 40 && follower.periods.load() >= 40; }));
    CHECK(set->state(0) == DeviceState::Running && set->state(1) == DeviceState::Running);
    // The count moves after the period ran: waited on, not read once.
    CHECK(wait_for([&] { return set->frames(1) >= 40ull * kPeriod; }));
    CHECK(set->frames(5) == 0 && set->state(5) == DeviceState::Closed);
    CHECK(!master.wrong_input.load() && !follower.wrong_input.load());
    CHECK(wait_for([&] { return master_card.cycles.load() > 45 && follower_card.cycles.load() > 45; }));
    CHECK(played_channel0(master_card) == 0.5f);
    CHECK(played_channel0(follower_card) == 0.25f);
    CHECK(follower.gaps.load() == 0);

    // A follower's xrun is its own: counted on it, its clock jumps a period.
    follower_card.xruns_to_throw = 1;
    CHECK(wait_for([&] { return set->xruns(1) == 1 && follower.gaps.load() == kPeriod; }));
    CHECK(set->xruns(0) == 0);
    CHECK(!set->fatal());

    // A follower unplugged: Gone, never fatal, the master runs on.
    follower_card.unplugged = true;
    CHECK(wait_for([&] { return set->state(1) == DeviceState::Gone; }));
    const uint32_t after = master.periods.load();
    CHECK(wait_for([&] { return master.periods.load() > after + 10; }));
    CHECK(!set->fatal());
    CHECK(set->enumerate().size() == 1);

    // The master unplugged: fatal, naming it.
    master_card.unplugged = true;
    CHECK(wait_for([&] { return set->fatal(); }));
    CHECK(set->fatal_reason().find("clock master") != std::string::npos);

    set->deactivate();
    set->deactivate();
    CHECK(set->state(0) == DeviceState::Gone);
}

void deactivate_stops_every_thread() {
    std::vector<Unit> units = {{usb_card(1, "UMC1820"), fast_state()},
                               {usb_card(2, "UMC1820_1"), fast_state()}};
    auto set = make_set(units);
    Master master;
    Follower follower;
    std::string why;
    CHECK(set->open(two("serial-b@1-4:1.0", "serial-a@1-3:1.0"), master, {&follower}, why));
    CHECK(set->activate(why));
    CHECK(wait_for([&] { return master.periods.load() >= 5 && follower.periods.load() >= 5; }));
    set->deactivate();
    const uint32_t m = master.periods.load();
    const uint32_t f = follower.periods.load();
    // After deactivate() returns no callback runs: the counts are final.
    for (int i = 0; i < 20; ++i) std::this_thread::yield();
    CHECK(master.periods.load() == m && follower.periods.load() == f);
    CHECK(set->state(0) == DeviceState::Closed && set->state(1) == DeviceState::Closed);
    CHECK(set->buffer_frames() == 0);

    // Opened again with the roles swapped: the clock master moved.
    Master master2;
    Follower follower2;
    CHECK(set->open(two("serial-a@1-3:1.0", "serial-b@1-4:1.0"), master2, {&follower2}, why));
    CHECK(set->card_of(0) == "UMC1820_1");
    CHECK(set->activate(why));
    CHECK(!set->open(two("serial-a@1-3:1.0", "serial-b@1-4:1.0"), master2, {&follower2}, why));
    CHECK(wait_for([&] { return master2.periods.load() >= 5 && follower2.periods.load() >= 5; }));
    CHECK(master.periods.load() == m && follower.periods.load() == f);
    set->deactivate();
}

}  // namespace

// The dropout log and the state publisher read xrun counts from their own
// threads while the control thread lets the set go and opens it again.
void xruns_are_read_across_close_and_reopen() {
    std::vector<Unit> units{{usb_card(1, "UMC1820"), fast_state()},
                            {usb_card(2, "UMC1820_1"), fast_state()}};
    auto set = make_set(units);
    std::atomic<bool> done{false};
    std::atomic<uint64_t> reads{0};
    std::thread reader([&] {
        while (!done.load(std::memory_order_relaxed)) {
            for (uint32_t d = 0; d < sonora::backend::kMaxDevices; ++d) {
                CHECK(set->xruns(d) == 0);
            }
            reads.fetch_add(1, std::memory_order_relaxed);
        }
    });
    CHECK(wait_for([&] { return reads.load() > 0; }));
    for (int turn = 0; turn < 2000; ++turn) {
        const auto present = set->enumerate();
        DeviceSetConfig config;
        config.master = present[0].id;
        config.followers = {present[1].id};
        config.required_rate = 48000;
        Master master;
        Follower follower;
        const std::vector<DeviceStream*> followers{&follower};
        std::string error;
        CHECK(set->open(config, master, followers, error));
        set->deactivate();   // the next open() destroys the streams
    }
    done = true;
    reader.join();
}

int main() {
    xruns_are_read_across_close_and_reopen();
    enumerate_by_unit_key();
    refusals();
    runs_both_directions_and_losses();
    deactivate_stops_every_thread();
    if (failures == 0) std::printf("alsa_device_set: ok\n");
    return failures == 0 ? 0 : 1;
}
