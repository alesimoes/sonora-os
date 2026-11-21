// SPDX-License-Identifier: GPL-3.0-or-later
//
// The engine's side of ONE render host (ADR-0305), for test_render_mode_host:
// a channel region, a clock of the host's own, the control socket, and the
// waiting render loop S3's RenderChainRunner will run (submit, tick, wake
// this host's clock alone, then wait on done_word with a wall limit). Not
// the engine's code: a reference the host is checked against, as
// contracts/plugin/tests/fake_render_host.h is the host's reference.
#pragma once

#include "ipc.h"
#include "sonora/platform/ipc.h"
#include "sonora/platform/wake.h"
#include "sonora/plugin/host_control.h"
#include "sonora/plugin/protocol.h"
#include "sonora/plugin/render_mode.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <deque>
#include <memory>
#include <string>
#include <vector>

#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>

namespace sonora::render_test {

namespace pc = plugin::control;
using plugin_host::monotonic_ns;

constexpr uint32_t kRate = 48000;
constexpr uint32_t kBlock = 128;
constexpr uint32_t kMaxFrames = 1024;

struct Instance {
    std::string id;           // LV2 URI, or "vst3:" + class id
    uint32_t params = 1;      // the dense count the scan would have seen
    float seed = -1.f;        // parameter 0's value before the host starts (< 0: none)
};

struct Start {
    std::vector<Instance> chain;
    uint32_t wire = pc::kHostWireVersion;  // the EngineHello's
    int render_before_load = 1;            // SetRenderMode{true} messages before Load
    bool render_after_load = false;        // one more after Load: a protocol error
    plugin::WakeMode clock = plugin::WakeMode::Futex;
};

enum class Outcome { Done, TimedOut, Exited, Faulted };

class RenderHost {
public:
    RenderHost(std::string exe, std::vector<std::string> bundles)
        : exe_(std::move(exe)), bundles_(std::move(bundles)) {}
    ~RenderHost() { kill_now(); release(); }

    plugin::ChannelHeader* h = nullptr;

    bool start(const Start& s) {
        std::vector<uint32_t> counts;
        for (const Instance& i : s.chain) counts.push_back(i.params);
        map_ = plugin::make_param_map(counts.data(), uint32_t(counts.size()));
        layout_ = plugin::make_layout(1, kMaxFrames, map_.param_slots);
        std::string err;
        if (!plugin_host::create_region(layout_.region_size, region_, err) ||
            !plugin_host::create_region(4096, clock_region_, err)) {
            std::printf("  cannot create a region: %s\n", err.c_str());
            return false;
        }
        h = plugin::init_header(region_.base, layout_, kRate, kBlock, uint32_t(counts.size()), counts.data(), 70);
        table_ = plugin::value_table(region_.base, layout_);
        store_.assign(map_.param_slots, 0.f);
        for (uint32_t i = 0; i < s.chain.size(); ++i)
            if (s.chain[i].seed >= 0.f)
                if (const int64_t slot = plugin::param_slot(map_, i, 0); slot >= 0) {
                    store_[std::size_t(slot)] = s.chain[i].seed;
                    plugin::seed_value(table_, uint32_t(slot), s.chain[i].seed);
                }
        // Its own clock, never shared: a submit wakes this host alone.
        clock_ = plugin::init_clock(clock_region_.base, kRate, kBlock, s.clock);
        if (!plugin_host::share_read_only(clock_region_, clock_ro_, err)) {
            std::printf("  cannot share the clock: %s\n", err.c_str());
            return false;
        }
        int child_end = -1;
        if (!platform::ControlChannel::pair(ctl_, child_end, err)) {
            std::printf("  cannot create the control socket: %s\n", err.c_str());
            return false;
        }
        queue_handshake(s);
        spawn(child_end);
        platform::ControlChannel::close_handle(child_end);
        pump(0);
        return pid_ > 0;
    }

    // Not RT: the bounce's control side waits for Ready (or an exit).
    plugin::HostState wait_ready(uint64_t timeout_ns) {
        const uint64_t end = monotonic_ns() + timeout_ns;
        for (;;) {
            const auto st = plugin::checked_state(h->state.load(std::memory_order_acquire));
            if (st != plugin::HostState::Starting || !alive() || monotonic_ns() > end) return st;
            pump(20);
        }
    }

    // A change to parameter `param` of `instance`, landing at frame 0 of the
    // next block, the way the audio thread sends it.
    void change(uint32_t instance, uint32_t param, float value) {
        if (const int64_t slot = plugin::param_slot(map_, instance, param); slot >= 0) store_[std::size_t(slot)] = value;
        pending_.push_back({0, instance, param, 0, value});
    }

    // The render loop's one block: submit, then wait for it however long it
    // takes, up to `limit_ns` (the bounce's per-block wall timeout).
    Outcome render(const float* in, float* out, uint64_t limit_ns) {
        if (eng_.resync) {
            float bypass[plugin::kMaxInstances] = {};
            plugin::store_values(*h, eng_, table_, layout_, store_.data(), bypass, map_.instance_count);
        }
        std::memcpy(plugin::input_plane(region_.base, layout_, 0), in, kBlock * sizeof(float));
        for (plugin::ParamChange p : pending_) {
            p.block = plugin::next_block(eng_);
            plugin::send_param(*h, eng_, table_, map_, p);
        }
        pending_.clear();
        plugin::submit_block(*h, eng_, kBlock);
        plugin::publish_tick(*clock_);
        platform::wake_all(clock_->tick);
        const uint64_t end = monotonic_ns() + limit_ns;
        for (;;) {
            const uint32_t seen = h->done_word.load(std::memory_order_acquire);
            if (plugin::channel_idle(*h, eng_)) {
                plugin::collect_output(out, plugin::output_plane(region_.base, layout_, 0), kBlock);
                return Outcome::Done;
            }
            if (plugin::checked_state(h->state.load(std::memory_order_acquire)) == plugin::HostState::Faulted)
                return Outcome::Faulted;
            if (!alive()) return Outcome::Exited;
            const uint64_t now = monotonic_ns();
            if (now >= end) return Outcome::TimedOut;
            plugin_host::wait_for_change(h->done_word, seen, std::min<uint64_t>(end - now, 100'000'000));
        }
    }

    // The first message of type `t` within `timeout_ms`, pumping.
    bool expect(pc::Type t, std::string& out, int timeout_ms) {
        const uint64_t end = monotonic_ns() + uint64_t(timeout_ms) * 1000000ull;
        for (;;) {
            for (auto it = inbox_.begin(); it != inbox_.end(); ++it) {
                pc::Type got;
                if (pc::peek_type(*it, got) && got == t) {
                    out = std::move(*it);
                    inbox_.erase(it);
                    return true;
                }
            }
            if (closed_ || monotonic_ns() >= end) return false;
            pump(20);
        }
    }

    // The exit code, or -1 when it did not exit within `timeout_ns` or died
    // of a signal.
    int wait_exit(uint64_t timeout_ns) {
        const uint64_t end = monotonic_ns() + timeout_ns;
        while (alive() && monotonic_ns() < end) pump(5);
        pump(0);
        if (alive()) return -1;
        return WIFEXITED(status_) ? WEXITSTATUS(status_) : -1;
    }

    std::size_t inbox_size() const { return inbox_.size(); }
    bool alive() {
        if (reaped_ || pid_ <= 0) return false;
        if (waitpid(pid_, &status_, WNOHANG) == pid_) reaped_ = true;
        return !reaped_;
    }
    void kill_now() {
        if (pid_ > 0 && !reaped_) {
            kill(pid_, SIGKILL);
            waitpid(pid_, &status_, 0);
            reaped_ = true;
        }
    }

private:
    template <class M>
    void queue(const M& m) {
        std::string bytes, e;
        pc::encode(m, bytes);
        if (!link_.queue(bytes, e)) std::printf("  cannot queue a message: %s\n", e.c_str());
    }

    // What the engine writes before the host says anything (handshake 1).
    void queue_handshake(const Start& s) {
        pc::EngineHello hello;
        hello.wire_version = s.wire;
        queue(hello);
        for (int k = 0; k < s.render_before_load; ++k) queue(pc::SetRenderMode{true});
        pc::Load load;
        for (const Instance& i : s.chain) {
            pc::LoadInstance li;
            const bool vst3 = i.id.rfind("vst3:", 0) == 0;
            li.format = vst3 ? pc::Format::Vst3 : pc::Format::Lv2;
            li.id = vst3 ? i.id.substr(5) : i.id;
            li.params = i.params;
            load.instances.push_back(std::move(li));
        }
        queue(load);
        if (s.render_after_load) queue(pc::SetRenderMode{true});
    }

    void spawn(int child_end) {
        const std::string pid = std::to_string(getpid());
        std::vector<const char*> argv = {exe_.c_str(), "--control-fd", "3", "--shm-fd", "4", "--clock-fd", "5",
                                         "--engine-pid", pid.c_str()};
        for (const std::string& b : bundles_) {
            argv.push_back("--bundle");
            argv.push_back(b.c_str());
        }
        argv.push_back(nullptr);
        const int shm = region_.handle, clk = clock_ro_;
        pid_ = fork();
        if (pid_ != 0) return;
        const int s = fcntl(shm, F_DUPFD, 10), k = fcntl(clk, F_DUPFD, 10), c = fcntl(child_end, F_DUPFD, 10);
        if (s < 0 || k < 0 || c < 0 || dup2(c, 3) < 0 || dup2(s, 4) < 0 || dup2(k, 5) < 0) _exit(126);
        execv(exe_.c_str(), const_cast<char* const*>(argv.data()));
        _exit(127);
    }

    void pump(int timeout_ms) {
        if (!ctl_ || closed_) return;
        pollfd p{ctl_->native_handle(), short(POLLIN | (link_.wants_write() ? POLLOUT : 0)), 0};
        if (::poll(&p, 1, timeout_ms) < 0) return;
        std::string e;
        const pc::Io f = link_.flush([&](std::string_view d) { return io(ctl_->send(d, 0, e)); });
        if (f == pc::Io::Closed || f == pc::Io::Error) closed_ = true;
        const pc::Io r = link_.drain(
            [&](std::string& d) { return io(ctl_->receive(d, pc::kMaxFrameBytes, nullptr, 0, e)); },
            [&](std::string_view m) {
                inbox_.emplace_back(m);
                return true;
            },
            e, monotonic_ns());
        if (r == pc::Io::Closed || r == pc::Io::Error) closed_ = true;
    }

    static pc::Io io(platform::IoStatus s) {
        switch (s) {
        case platform::IoStatus::Ok: return pc::Io::Ok;
        case platform::IoStatus::WouldBlock: return pc::Io::WouldBlock;
        case platform::IoStatus::Closed: return pc::Io::Closed;
        default: return pc::Io::Error;
        }
    }

    void release() {
        ctl_.reset();
        plugin_host::close_handle(clock_ro_);
        plugin_host::release_region(clock_region_);
        plugin_host::release_region(region_);
    }

    std::string exe_;
    std::vector<std::string> bundles_;
    plugin_host::SharedRegion region_, clock_region_;
    int clock_ro_ = -1;
    plugin::ClockHeader* clock_ = nullptr;
    plugin::Layout layout_{};
    plugin::ParamMap map_;
    std::atomic<float>* table_ = nullptr;
    std::vector<float> store_;
    std::vector<plugin::ParamChange> pending_;
    plugin::EngineChannel eng_ = plugin::make_engine_channel(kBlock);
    std::unique_ptr<platform::ControlChannel> ctl_;
    pc::Link link_;
    std::deque<std::string> inbox_;
    bool closed_ = false;
    pid_t pid_ = -1;
    int status_ = 0;
    bool reaped_ = false;
};

}  // namespace sonora::render_test
