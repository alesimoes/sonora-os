// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/platform/process.h"
#include "sonora/plugin_client/host_supervisor.h"
#include "sonora/render_host_process.h"

#include <algorithm>
#include <chrono>
#include <utility>

#include "sonora/platform/wake.h"
#include "sonora/plugin_client/plugin_client.h"

namespace sonora {

namespace {

class ProcessRenderHost final : public RenderHost {
public:
    explicit ProcessRenderHost(std::unique_ptr<plugin_client::HostProcess> p) : p_(std::move(p)) {}

    plugin::ChannelHeader& header() override { return p_->header(); }
    void* region() override { return p_->region(); }
    const plugin::Layout& layout() const override { return p_->layout(); }
    const plugin::ParamMap& map() const override { return p_->map(); }
    plugin::ClockHeader* clock() override { return p_->render_clock(); }
    Startup poll_startup(uint64_t now_ms, std::string& error) override {
        switch (p_->poll_startup(now_ms, error)) {
            case plugin_client::HostProcess::Startup::Ready: return Startup::Ready;
            case plugin_client::HostProcess::Startup::Failed: return Startup::Failed;
            case plugin_client::HostProcess::Startup::Starting: break;
        }
        return Startup::Starting;
    }
    uint32_t latency_frames() const override { return p_->latency_frames(); }
    bool running() override { return p_->running(); }
    std::string exit_text() override { return p_->exit_text(); }
    bool pump(uint64_t now_ms, std::string& error) override {
        if (!p_->pump(now_ms)) {
            error = p_->protocol_fault();
            return false;
        }
        (void)p_->take_messages();
        return true;
    }

private:
    // Destroyed first: its destructor kills the host and reaps it, so the
    // region and its clock go after the process does.
    std::unique_ptr<plugin_client::HostProcess> p_;
};

class SupervisorRenderFactory final : public RenderHostFactory {
public:
    SupervisorRenderFactory(const plugin_client::SupervisorConfig& sc, const plugin_client::ClientConfig& cc)
        : client_(cc), supervisor_(sc, client_) {}

    bool ok() const { return supervisor_.ok(); }
    const std::string& why() const { return supervisor_.why(); }

    std::unique_ptr<RenderHost> spawn(const plugin_client::ChainSpec& spec, std::string& error) override {
        auto p = supervisor_.spawn(spec, error);
        if (!p) return nullptr;
        return std::make_unique<ProcessRenderHost>(std::move(p));
    }

private:
    // The supervisor attaches its session clock to a client; nothing of the
    // client runs here (the render runner writes the regions itself).
    plugin_client::PluginClient client_;
    plugin_client::HostSupervisor supervisor_;
};

class SteadyRenderTiming final : public RenderTiming {
public:
    uint64_t now_ns() override {
        return uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(
                            std::chrono::steady_clock::now().time_since_epoch())
                            .count());
    }
    void wait_change(const std::atomic<uint32_t>& word, uint32_t seen, uint64_t max_ns) override {
        platform::wait_for_change(word, seen, max_ns);
    }
};

}  // namespace

std::unique_ptr<RenderHostFactory> make_render_host_factory(const RenderHostConfig& config, uint32_t sample_rate,
                                                            uint32_t block_frames, std::string& error) {
    plugin_client::ClientConfig cc;
    cc.block_frames = block_frames;
    plugin_client::SupervisorConfig sc;
    sc.host_path = config.host_path;
    sc.bundles = config.bundles;
    sc.sample_rate = sample_rate;
    sc.block_frames = block_frames;
    sc.max_frames = std::max<uint32_t>(block_frames, 1024);
    sc.host_rt_priority = 0;
    sc.ready_timeout_ms = 30'000;
    sc.scratch_dir = config.scratch_dir;
    sc.render_mode = true;
    auto f = std::make_unique<SupervisorRenderFactory>(sc, cc);
    if (!f->ok()) {
        error = f->why();
        return nullptr;
    }
    return f;
}

std::shared_ptr<RenderTiming> steady_render_timing() { return std::make_shared<SteadyRenderTiming>(); }

}  // namespace sonora
