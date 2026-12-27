// SPDX-License-Identifier: GPL-3.0-or-later
//
// In-process render hosts for the offline bounce with inserts (ADR-0305):
// a region laid out by contracts/plugin protocol.h, a plug-in that scales
// by its parameter 0 and delays by `delay` frames (so the chain reports
// block + delay, as a real host reports chain + IPC block), and a clock
// that moves only when the bounce looks at it or sleeps. A sleep is where
// the hosts run: no thread, no wall clock.
#pragma once

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "sonora/platform/process.h"
#include "sonora/plugin_client/host_supervisor.h"
#include "sonora/render_host.h"

namespace sonora::render_test {

struct FakeBehaviour {
    uint32_t delay = 0;              // the plug-in's own latency, frames
    uint32_t passes_per_block = 1;   // 0: hangs on its first block
    uint64_t crash_after = 0;        // the process ends after this many blocks; 0 never
    uint64_t relatency_after = 0;    // latency_generation moves after this many; 0 never
};

class FakeHost;

class FakeTiming final : public RenderTiming {
public:
    uint64_t now_ns() override { return now_ += 1000; }
    void wait_change(const std::atomic<uint32_t>&, uint32_t, uint64_t max_ns) override;
    std::vector<FakeHost*> hosts;
    uint64_t sleeps = 0;

private:
    uint64_t now_ = 1'000'000'000;
};

class FakeHost final : public RenderHost {
public:
    FakeHost(const plugin_client::ChainSpec& spec, uint32_t rate, uint32_t block, FakeBehaviour b,
             FakeTiming& timing)
        : b_(b), timing_(timing), spec_(spec) {
        map_ = plugin::make_param_map(spec.param_counts.data(), uint32_t(spec.param_counts.size()));
        // A widened chain (ADR-0367) leaves two planes from one, as a real
        // host's region is laid out.
        const uint32_t in = spec.channels + spec.key_channels;
        const bool widens = spec.out_channels > spec.channels;
        layout_ = plugin::make_layout(in, widens ? spec.out_channels : in, block, map_.param_slots);
        mem_ = static_cast<unsigned char*>(std::aligned_alloc(64, (layout_.region_size + 63) / 64 * 64));
        std::memset(mem_, 0, layout_.region_size);
        h_ = plugin::init_header(mem_, layout_, rate, block, uint32_t(spec.param_counts.size()),
                                 spec.param_counts.data(), 0, widens ? spec.widening_instance : 0);
        std::atomic<float>* table = plugin::value_table(mem_, layout_);
        for (uint32_t s = 0; s < map_.param_slots; ++s)
            plugin::seed_value(table, s, s < spec.values.size() ? spec.values[s] : 0.f);
        h_->latency_frames.store(block + b.delay, std::memory_order_relaxed);
        h_->state.store(uint32_t(plugin::HostState::Ready), std::memory_order_release);
        history_.assign(layout_.out_channels, std::vector<float>(b.delay + block, 0.f));
        timing_.hosts.push_back(this);
    }
    ~FakeHost() override {
        timing_.hosts.erase(std::find(timing_.hosts.begin(), timing_.hosts.end(), this));
        std::free(mem_);
    }

    plugin::ChannelHeader& header() override { return *h_; }
    void* region() override { return mem_; }
    const plugin::Layout& layout() const override { return layout_; }
    const plugin::ParamMap& map() const override { return map_; }
    plugin::ClockHeader* clock() override { return nullptr; }
    Startup poll_startup(uint64_t, std::string&) override { return Startup::Ready; }
    uint32_t latency_frames() const override { return h_->latency_frames.load(std::memory_order_relaxed); }
    bool running() override { return alive_; }
    std::string exit_text() override { return "killed by signal 9"; }
    bool pump(uint64_t, std::string&) override { return true; }

    const plugin_client::ChainSpec& spec() const { return spec_; }
    uint64_t blocks_done() const { return done_; }

    // One pass of the host's thread.
    void pass() {
        if (!alive_) return;
        const uint64_t submitted = h_->submitted_block.load(std::memory_order_acquire);
        if (submitted == last_) return;
        if (working_ != submitted) {
            working_ = submitted;
            spent_ = 0;
        }
        h_->current_instance.store(0, std::memory_order_relaxed);
        if (b_.passes_per_block == 0 || ++spent_ < b_.passes_per_block) return;
        const uint32_t frames = h_->submitted_frames.load(std::memory_order_relaxed);
        const float gain = map_.param_slots > 0 ? plugin::value_table(mem_, layout_)[0].load() : 1.f;
        for (uint32_t c = 0; c < layout_.out_channels; ++c) {
            std::vector<float>& line = history_[c];
            // The side a widening chain makes is the mono one inverted, so
            // the two are told apart.
            const bool made = c >= layout_.channels;
            const float side = made ? -gain : gain;
            const float* in = plugin::input_plane(mem_, layout_, made ? 0 : c);
            float* out = plugin::output_plane(mem_, layout_, c);
            // line holds the last `delay` inputs, then this block.
            std::memcpy(line.data() + b_.delay, in, frames * sizeof(float));
            for (uint32_t i = 0; i < frames; ++i) out[i] = line[i] * side;
            std::memmove(line.data(), line.data() + frames, b_.delay * sizeof(float));
        }
        h_->current_instance.store(-1, std::memory_order_relaxed);
        last_ = submitted;
        ++done_;
        h_->completed_block.store(submitted, std::memory_order_release);
        h_->done_word.fetch_add(1, std::memory_order_release);
        if (b_.relatency_after != 0 && done_ == b_.relatency_after)
            h_->latency_generation.fetch_add(1, std::memory_order_release);
        if (b_.crash_after != 0 && done_ == b_.crash_after) alive_ = false;
    }

private:
    FakeBehaviour b_;
    FakeTiming& timing_;
    plugin_client::ChainSpec spec_;
    plugin::ParamMap map_;
    plugin::Layout layout_;
    unsigned char* mem_ = nullptr;
    plugin::ChannelHeader* h_ = nullptr;
    std::vector<std::vector<float>> history_;
    bool alive_ = true;
    uint64_t last_ = 0;
    uint64_t working_ = 0;
    uint32_t spent_ = 0;
    uint64_t done_ = 0;
};

inline void FakeTiming::wait_change(const std::atomic<uint32_t>&, uint32_t, uint64_t max_ns) {
    now_ += max_ns;
    ++sleeps;
    for (FakeHost* h : hosts) h->pass();
}

class FakeFactory final : public RenderHostFactory {
public:
    FakeFactory(uint32_t rate, uint32_t block, FakeBehaviour b, FakeTiming& timing,
                std::vector<plugin_client::ChainSpec>* specs)
        : rate_(rate), block_(block), b_(b), timing_(timing), specs_(specs) {}
    std::unique_ptr<RenderHost> spawn(const plugin_client::ChainSpec& spec, std::string&) override {
        if (specs_ != nullptr) specs_->push_back(spec);
        return std::make_unique<FakeHost>(spec, rate_, block_, b_, timing_);
    }

private:
    uint32_t rate_, block_;
    FakeBehaviour b_;
    FakeTiming& timing_;
    std::vector<plugin_client::ChainSpec>* specs_;
};

}  // namespace sonora::render_test
