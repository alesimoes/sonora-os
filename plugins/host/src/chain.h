// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// A linear chain of plugins, of any format, processing `channels` channels.
// A mono plugin in a multichannel chain is replicated once per channel; any
// other mismatch between what a plugin declares and the chain is refused.
// Beside the signal the chain may carry key channels (sidechain_channels),
// which every plugin with a key input reads and none writes.
//
// A mono chain may be made stereo by one insert (ADR-0367, ChainConfig::
// widen_at): that insert runs mono in, stereo out when it declares 1 in and
// 2 out, or as a stereo plugin fed the mono signal on both inputs; every
// insert after it runs at 2 channels, a mono one replicated.
//
// Every audio buffer the plugins see is private to this process and followed
// by a guard region of canary words. A plugin that writes more than it
// declared hits the canaries, which is how "declares 2 channels and writes 8"
// is caught instead of trusted.

#include "processor.h"
#include "response_hooks.h"
#include "sonora/plugin/protocol.h"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace sonora::plugin_host {

class Chain {
public:
    Chain(PluginSource& source, const ChainConfig& config);
    ~Chain();
    Chain(const Chain&) = delete;
    Chain& operator=(const Chain&) = delete;

    // `paths`: this instance's plugin-file folders (state_paths.h), or null
    // for none (--probe, --list). Outlives the chain.
    bool add(const std::string& id, ChainError& error, StatePaths* paths = nullptr);
    // The mapped telemetry region (read-write here), set before add(): the
    // plugin of chain instance n is handed block n. Null: none.
    void set_telemetry(void* region_base) { telemetry_base_ = region_base; }
    // Run blocks of silence and check what each plugin did against what it
    // declared. Must pass before the chain is offered to the engine.
    bool validate(ChainError& error);

    // The processing thread. No allocation, no lock, no I/O. `in` is
    // channels + sidechain_channels buffers, the key channels last; `out`
    // is out_channels() buffers. Every NaN or
    // Inf a plugin writes is replaced by 0 before the next plugin sees it and
    // counted against that plugin in report->instances[k].nonfinite_samples.
    // Returns false, with `error` set, when a plugin wrote outside its
    // buffers; the process must then be considered corrupt.
    bool process(const float* const* in, float* const* out, uint32_t frames,
                 plugin::ChannelHeader* report, ChainError& error) noexcept SONORA_RT;

    // The main thread, concurrently with process(): Processor::control for
    // every plugin, then the response curves of every native instance whose
    // parameters changed (ADR-0272 amendment 2026-11-17).
    void control();
    // The band instance `i`'s graph shows on curve 1; -1 for none. Main thread.
    void set_graph_band(std::size_t i, int32_t band) { responses_.set_band(i, band); }
    // The main thread, while process() is not running: re-activates every
    // plugin (Processor::reactivate). False, with `error` set, when one
    // refused, or was not re-activated by `deadline_ns` (monotonic_ns); the
    // chain must then not run.
    bool reactivate(uint64_t deadline_ns, ChainError& error);

    // Parameters by dense index (contracts/plugin). The processing thread,
    // between blocks; false when the plugin will not take it.
    bool set_param(uint32_t instance, uint32_t dense, float value, uint32_t offset) noexcept SONORA_RT;
    bool replace_param(uint32_t instance, uint32_t dense, float value) noexcept SONORA_RT;
    // --set, by symbol, before validation.
    bool set_control(uint32_t instance, const std::string& symbol, float value);
    uint32_t param_count(std::size_t i) const;
    std::string param_key(std::size_t i, uint32_t dense) const;
    std::string param_symbol(std::size_t i, uint32_t dense) const;
    float param_default(std::size_t i, uint32_t dense) const;

    // kBypassParam (ADR-0012 §5.1), latency-compensated so a toggle never
    // shifts timing: through the plugin's own bypass parameter when it has
    // one, otherwise by playing the instance's input delayed by its reported
    // latency, crossfaded over one block. Host-side bypass applies at the
    // block start. The processing thread.
    bool set_bypass(uint32_t instance, bool bypassed, uint32_t offset) noexcept SONORA_RT;
    bool designated_bypass(std::size_t i) const;
    // After validate(), not RT: the delay lines for host-side bypass, sized
    // from the latency each plugin reported then, with headroom. A plugin
    // whose latency later grows past the headroom is bypassed with the
    // delay clamped there (kBypassHeadroomFrames).
    void prepare_bypass();

    // HostControl (contracts/plugin host_control.h). The main thread; see
    // Processor for which may run beside process().
    void param_range(std::size_t i, uint32_t dense, float& min, float& max) const {
        slots_[i]->param_range(dense, min, max);
    }
    const PortInfo& param_port(std::size_t i, uint32_t dense) const { return slots_[i]->param_port(dense); }
    void set_touch_sink(TouchSink* sink) {
        for (std::size_t k = 0; k < slots_.size(); ++k) slots_[k]->set_touch_sink(sink, static_cast<uint32_t>(k));
    }
    SaveResult save_state(std::size_t i, std::vector<std::string>& sections, std::string& error) {
        return slots_[i]->save_state(sections, error);
    }
    bool restore_state(std::size_t i, const std::vector<std::string>& sections, uint64_t deadline_ns,
                       std::string& error) {
        return slots_[i]->restore_state(sections, deadline_ns, error);
    }
    bool set_file(std::size_t i, const std::string& slot, const std::string& path, uint64_t deadline_ns,
                  std::string& error) {
        return slots_[i]->set_file(slot, path, deadline_ns, error);
    }
    bool describe_value(std::size_t i, uint32_t dense, float value, std::string& out) const {
        return slots_[i]->describe_value(dense, value, out);
    }
    float bypass_value(std::size_t i, bool bypassed) const { return slots_[i]->bypass_value(bypassed); }
    uint64_t work_refused(std::size_t i) const { return slots_[i]->work_refused(); }
    // A touch's current value, `param` as touches carry it (a dense index,
    // or kBypassParam with 1 = bypassed).
    bool current_touch_value(std::size_t i, uint32_t param, float& v) const {
        if (i >= slots_.size()) return false;
        const Processor& p = *slots_[i];
        if (param != plugin::kBypassParam) return p.current_value(param, v);
        const int d = p.bypass_param();
        float raw = 0.f;
        if (d < 0 || !p.current_value(static_cast<uint32_t>(d), raw)) return false;
        v = (raw > 0.5f) == (p.bypass_value(true) > 0.5f) ? 1.f : 0.f;
        return true;
    }

    // One slot's processor, for the one-shot modes (--read-preset) that ask
    // a plugin what a chain never does. The main thread.
    Processor& processor(std::size_t i) { return *slots_[i]; }

    std::size_t size() const { return slots_.size(); }
    // The chain's output channels: its input's, or 2 for a widened one.
    uint32_t out_channels() const { return out_channels_; }
    uint32_t instance_latency(std::size_t i) const noexcept SONORA_RT;
    uint32_t total_latency() const noexcept SONORA_RT;
    uint32_t replicas(std::size_t i) const;
    const PluginInfo& info(std::size_t i) const;

    static constexpr uint32_t kBypassHeadroomFrames = 4096;

private:
    float* buffer(std::size_t stage, uint32_t channel);
    std::unique_ptr<Processor> instantiate(const std::string& id, ChainConfig config, std::size_t stage,
                                           uint32_t in_width, uint32_t out_width, ChainError& error);
    void copy_key(const float* const* in, uint32_t frames) noexcept;
    void fill_canaries(uint32_t frames);
    bool canaries_intact(uint32_t from_frame, uint32_t words) const noexcept;
    uint64_t sanitise_stage(std::size_t stage, uint32_t frames) noexcept;
    void run_bypass(std::size_t k, uint32_t frames) noexcept SONORA_RT;

    struct BypassLine {
        bool on = false, was = false;
        uint32_t mask = 0, write = 0;
        std::vector<std::vector<float>> ring;  // per channel, power-of-two size
    };

    PluginSource& source_;
    ChainConfig config_;
    std::vector<std::unique_ptr<Processor>> slots_;
    ResponseHooks responses_;  // one per slot; cleared before slots_ goes
    void* telemetry_base_ = nullptr;
    std::vector<BypassLine> bypass_;  // one per slot; ring empty when designated
    // Stage k is slot k's input and slot k-1's output. Each channel buffer is
    // max_frames samples followed by guard_frames_ canary words. The inner
    // vectors never resize, so the pointers processors hold stay valid.
    std::vector<std::vector<float>> stages_;
    // The key: key_channels_ buffers of stride_, laid out like a stage, the
    // canaries included. Copied in again before every plugin, so what one
    // plugin writes into its key input is never another's key.
    std::vector<float> key_;
    // Stage k's width: the chain's input for k = 0, then each slot's output.
    std::vector<uint32_t> width_;
    // Per slot: a stereo plugin widening the chain, its input plane 1 a copy
    // of plane 0 made before it runs.
    std::vector<uint8_t> dual_;
    uint32_t out_channels_;
    uint32_t planes_;  // every stage's planes: the widest the chain gets
    uint32_t key_channels_;
    uint32_t guard_frames_;
    uint32_t stride_;
};

}  // namespace sonora::plugin_host
