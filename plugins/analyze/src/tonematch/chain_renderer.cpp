// SPDX-License-Identifier: GPL-3.0-or-later
#include "chain_renderer.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "sonora/ampcab/nam_file.h"
#include "sonora/native/amp.h"
#include "sonora/native/cab.h"
#include "sonora/native/compressor.h"
#include "sonora/native/deesser.h"
#include "sonora/native/delay.h"
#include "sonora/native/eq.h"
#include "sonora/native/gate.h"
#include "sonora/native/imager.h"
#include "sonora/native/mastering.h"
#include "sonora/native/multiband.h"
#include "sonora/native/reverb.h"
#include "sonora/native/saturator.h"
#include "sonora/native/vocal_balance.h"
#include "sonora/native/transient.h"
#include "sonora/wav_reader.h"

namespace sonora::analyze::tonematch {

struct NativeChainRenderer::Stage {
    std::string plugin;
    std::string resource;  // the capture or IR id this instance was built with
    bool cabinet = false;  // an amp built as a cabinet (cabinet_step)
    std::unique_ptr<native::Processor> proc;
    native::Cab* cab = nullptr;
    native::Amp* amp = nullptr;
    std::unique_ptr<ampcab::NamModel> nam;  // kept: the amp may refer to it
    std::vector<float> reconf;              // sanitised values at the last prepare
    double rate = 0.0;
    std::uint32_t channels = 0;
    bool prepared = false;
};

namespace {

const std::string& resource_of(const ProposalStep& s) {
    return s.plugin_id == "amp" && !cabinet_step(s) ? s.capture_id : s.ir_id;
}

// Channel 0 of the response behind `id`.
bool read_ir(const RenderResolvers& resolvers, const std::string& id, std::vector<float>& ir, double& rate,
             std::string& error) {
    const std::string path = resolvers.ir_path ? resolvers.ir_path(id) : std::string();
    if (path.empty()) {
        error = "tonematch: no file for impulse response '" + id + "'";
        return false;
    }
    WavReader r;
    if (!r.open(path, error)) return false;
    const std::size_t frames = static_cast<std::size_t>(r.frames());
    const std::size_t ch = std::max<std::size_t>(r.channels(), 1);
    std::vector<float> all(frames * ch);
    if (r.read(0, static_cast<std::int64_t>(frames), all.data()) != static_cast<std::int64_t>(frames) || frames == 0) {
        error = "tonematch: cannot read impulse response '" + id + "'";
        return false;
    }
    ir.resize(frames);
    for (std::size_t i = 0; i < frames; ++i) ir[i] = all[i * ch];
    rate = r.sample_rate();
    return true;
}

int param_index(const native::Descriptor& d, const std::string& id) {
    for (std::uint32_t i = 0; i < d.param_count; ++i)
        if (id == d.params[i].id) return static_cast<int>(i);
    return -1;
}

}  // namespace

NativeChainRenderer::NativeChainRenderer(RenderResolvers resolvers) : resolvers_(std::move(resolvers)) {}
NativeChainRenderer::~NativeChainRenderer() = default;

bool NativeChainRenderer::load_resource(Stage& st, const ProposalStep& step, std::string& error) {
    const std::string& id = resource_of(step);
    if ((step.plugin_id == "cab" || cabinet_step(step)) && !id.empty()) {
        std::vector<float> ir;
        double rate = 0.0;
        if (!read_ir(resolvers_, id, ir, rate, error)) return false;
        const bool taken = st.amp != nullptr
                               ? st.amp->load_ir(ir.data(), ir.size(), rate) == native::Amp::LoadResult::Ok
                               : [&] {
                                     const auto res = st.cab->load_ir(ir.data(), ir.size(), rate);
                                     return res == native::Cab::LoadResult::Ok || res == native::Cab::LoadResult::Truncated;
                                 }();
        if (!taken) {
            error = "tonematch: the cabinet refused impulse response '" + id + "'";
            return false;
        }
    } else if (step.plugin_id == "amp" && !id.empty()) {
        const std::string path = resolvers_.capture_path ? resolvers_.capture_path(id) : std::string();
        if (path.empty()) {
            error = "tonematch: no file for capture '" + id + "'";
            return false;
        }
        st.nam = std::make_unique<ampcab::NamModel>();
        if (!ampcab::read_nam_file(path, st.nam.get(), &error)) return false;
        std::string msg;
        const auto res = st.amp->load_nam(*st.nam, msg);
        if (res != native::Amp::LoadResult::Ok && res != native::Amp::LoadResult::Deferred) {
            error = "tonematch: the amp refused capture '" + id + "'" + (msg.empty() ? "" : ": " + msg);
            return false;
        }
    }
    st.resource = id;
    return true;
}

bool NativeChainRenderer::configure(Stage& st, const ProposalStep& step, double rate, std::uint32_t channels,
                                    std::string& error) {
    const native::Descriptor& d = st.proc->descriptor();
    std::vector<float> want(d.param_count);
    for (std::uint32_t i = 0; i < d.param_count; ++i) want[i] = d.params[i].def;
    for (const auto& p : step.params) {
        const int idx = param_index(d, p.id);
        if (idx < 0) {
            error = "tonematch: plugin '" + step.plugin_id + "' has no parameter '" + p.id + "'";
            return false;
        }
        want[std::size_t(idx)] = static_cast<float>(p.value);
    }
    for (std::uint32_t i = 0; i < d.param_count; ++i) want[i] = native::sanitize(d.params[i], want[i]);
    bool again = !st.prepared || st.rate != rate || st.channels != channels || st.reconf.size() != want.size();
    for (std::uint32_t i = 0; !again && i < d.param_count; ++i)
        again = d.params[i].reconfigures && st.reconf[i] != want[i];
    for (std::uint32_t i = 0; i < d.param_count; ++i) st.proc->set_param(i, want[i]);
    st.reconf = want;
    if (again) {
        if (!st.proc->prepare(rate, kRenderBlock, channels)) {
            error = "tonematch: plugin '" + step.plugin_id + "' refused " + std::to_string(channels) +
                    " channel(s) in blocks of " + std::to_string(kRenderBlock);
            return false;
        }
        st.prepared = true;
        st.rate = rate;
        st.channels = channels;
        ++prepares_;
    } else {
        st.proc->reset();
    }
    return true;
}

bool NativeChainRenderer::run(Stage& st, std::vector<std::vector<float>>& signal,
                              const std::vector<std::vector<float>>* key, std::string& error) {
    const std::size_t n = signal[0].size();
    const std::size_t lat = st.proc->latency();
    const std::uint32_t nch = static_cast<std::uint32_t>(signal.size());
    // The tail of `lat` zeros flushes the processor's own delay, so out[lat + i] is in[i] processed.
    std::vector<std::vector<float>> in(nch, std::vector<float>(n + lat, 0.0f));
    std::vector<std::vector<float>> out(nch, std::vector<float>(n + lat, 0.0f));
    for (std::uint32_t c = 0; c < nch; ++c) std::copy(signal[c].begin(), signal[c].end(), in[c].begin());
    // The key (ducking's side-chain) is padded like the input, so both stay aligned.
    std::vector<std::vector<float>> kin;
    std::vector<const float*> kp;
    if (key && !key->empty()) {
        kin.assign(key->size(), std::vector<float>(n + lat, 0.0f));
        for (std::size_t c = 0; c < key->size(); ++c)
            std::copy((*key)[c].begin(), (*key)[c].begin() + static_cast<std::ptrdiff_t>(std::min(n, (*key)[c].size())), kin[c].begin());
        kp.resize(kin.size());
    }
    std::vector<const float*> ip(nch);
    std::vector<float*> op(nch);
    for (std::size_t off = 0; off < n + lat; off += kRenderBlock) {
        const std::uint32_t frames = static_cast<std::uint32_t>(std::min<std::size_t>(kRenderBlock, n + lat - off));
        for (std::uint32_t c = 0; c < nch; ++c) {
            ip[c] = in[c].data() + off;
            op[c] = out[c].data() + off;
        }
        for (std::size_t c = 0; c < kin.size(); ++c) kp[c] = kin[c].data() + off;
        const native::AudioBuffers io{ip.data(), op.data(), kp.empty() ? nullptr : kp.data(), nch,
                                      static_cast<std::uint32_t>(kp.size()), frames};
        st.proc->process(io, nullptr, 0, native::Transport{});
    }
    for (std::uint32_t c = 0; c < nch; ++c) {
        for (std::size_t i = lat; i < out[c].size(); ++i)
            if (!std::isfinite(out[c][i])) {
                error = "tonematch: plugin '" + st.plugin + "' produced a non-finite sample";
                return false;
            }
        std::copy(out[c].begin() + static_cast<std::ptrdiff_t>(lat), out[c].end(), signal[c].begin());
    }
    return true;
}

bool NativeChainRenderer::render(const ChainProposal& chain, const MonoBuffer& di, MonoBuffer& out,
                                 std::string& error) {
    if (di.samples.empty()) {
        error = "tonematch: empty DI";
        return false;
    }
    std::vector<std::vector<float>> ch(1, di.samples);
    if (!render_planar(chain, ch, di.sample_rate, error)) return false;
    out.sample_rate = di.sample_rate;
    out.samples = std::move(ch[0]);
    return true;
}

namespace {

std::unique_ptr<native::Processor> make_builtin(const std::string& plugin, bool cabinet, native::Cab*& cab,
                                                native::Amp*& amp) {
    if (plugin == "eq") return native::make_eq();
    if (plugin == "saturator") return native::make_saturator();
    // Vocal Glue's chain (ADR-0312 §3): the same natives the host runs.
    if (plugin == "compressor") return native::make_compressor();
    if (plugin == "deesser") return native::make_deesser();
    if (plugin == "vocal_balance") return native::make_vocal_balance();
    if (plugin == "reverb") return native::make_reverb();
    if (plugin == "delay") return native::make_delay();
    if (plugin == "multiband") return native::make_multiband();
    // The drum chain (ADR-0325): dynamics ahead of the saturator.
    if (plugin == "gate") return native::make_gate();
    if (plugin == "transient") return native::make_transient();
    if (plugin == "imager") return native::make_imager();
    if (plugin == "mastering") return native::make_mastering();
    if (plugin == "cab") {
        auto c = native::make_cab();
        cab = c.get();
        return c;
    }
    if (plugin == "amp") {
        // A cabinet needs the plug-in's parameters; a capture only the five.
        auto a = cabinet ? native::make_amp_plugin() : native::make_amp();
        amp = a.get();
        return a;
    }
    return nullptr;
}

std::unique_ptr<native::Processor> make_processor(const RenderResolvers& r, const std::string& plugin, bool cabinet,
                                                  native::Cab*& cab, native::Amp*& amp) {
    if (auto p = make_builtin(plugin, cabinet, cab, amp)) return p;
    return r.extra_processor ? r.extra_processor(plugin) : nullptr;
}

}  // namespace

bool NativeChainRenderer::render_planar(const ChainProposal& chain, std::vector<std::vector<float>>& channels,
                                        double rate, std::string& error, Tap* tap,
                                        const std::vector<std::vector<float>>* key) {
    if (channels.empty() || channels[0].empty()) {
        error = "tonematch: empty audio";
        return false;
    }
    for (const auto& c : channels)
        if (c.size() != channels[0].size()) {
            error = "tonematch: channels of unequal length";
            return false;
        }
    const std::uint32_t nch = static_cast<std::uint32_t>(channels.size());
    std::size_t last_on_track = chain.steps.size();
    for (std::size_t i = 0; i < chain.steps.size(); ++i)
        if (chain.steps[i].target == StepTarget::Track) last_on_track = i;
    if (tap) tap->taken = false;
    std::size_t pos = 0;
    for (std::size_t si = 0; si < chain.steps.size(); ++si) {
        const ProposalStep& step = chain.steps[si];
        if (step.target != StepTarget::Track) continue;  // sends are not part of a render
        if (pos < stages_.size() && (stages_[pos]->plugin != step.plugin_id || stages_[pos]->resource != resource_of(step) || stages_[pos]->cabinet != cabinet_step(step)))
            stages_.resize(pos);
        if (pos >= stages_.size()) {
            auto st = std::make_unique<Stage>();
            st->plugin = step.plugin_id;
            st->cabinet = cabinet_step(step);
            st->proc = make_processor(resolvers_, step.plugin_id, st->cabinet, st->cab, st->amp);
            if (!st->proc) {
                error = "tonematch: no native processor '" + step.plugin_id + "' to render with";
                return false;
            }
            if (!load_resource(*st, step, error)) return false;
            stages_.push_back(std::move(st));
        }
        Stage& st = *stages_[pos];
        if (tap && si == last_on_track && step.plugin_id == tap->plugin) {
            tap->signal = channels;
            tap->taken = true;
        }
        if (!configure(st, step, rate, nch, error) || !run(st, channels, key, error)) return false;
        ++pos;
    }
    stages_.resize(pos);
    return true;
}

}  // namespace sonora::analyze::tonematch
