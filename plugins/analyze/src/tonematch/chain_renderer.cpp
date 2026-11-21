// SPDX-License-Identifier: GPL-3.0-or-later
#include "chain_renderer.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "sonora/ampcab/nam_file.h"
#include "sonora/native/amp.h"
#include "sonora/native/cab.h"
#include "sonora/native/eq.h"
#include "sonora/native/saturator.h"
#include "sonora/wav_reader.h"

namespace sonora::analyze::tonematch {

struct NativeChainRenderer::Stage {
    std::string plugin;
    std::string resource;  // the capture or IR id this instance was built with
    std::unique_ptr<native::Processor> proc;
    native::Cab* cab = nullptr;
    native::Amp* amp = nullptr;
    std::unique_ptr<ampcab::NamModel> nam;  // kept: the amp may refer to it
    std::vector<float> reconf;              // sanitised values at the last prepare
    double rate = 0.0;
    bool prepared = false;
};

namespace {

const std::string& resource_of(const ProposalStep& s) { return s.plugin_id == "amp" ? s.capture_id : s.ir_id; }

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
    if (step.plugin_id == "cab" && !id.empty()) {
        const std::string path = resolvers_.ir_path ? resolvers_.ir_path(id) : std::string();
        if (path.empty()) {
            error = "tonematch: no file for impulse response '" + id + "'";
            return false;
        }
        WavReader r;
        if (!r.open(path, error)) return false;
        const std::size_t frames = static_cast<std::size_t>(r.frames());
        const std::size_t ch = std::max<std::size_t>(r.channels(), 1);
        std::vector<float> all(frames * ch), ir(frames);
        if (r.read(0, static_cast<std::int64_t>(frames), all.data()) != static_cast<std::int64_t>(frames) || frames == 0) {
            error = "tonematch: cannot read impulse response '" + id + "'";
            return false;
        }
        for (std::size_t i = 0; i < frames; ++i) ir[i] = all[i * ch];
        const auto res = st.cab->load_ir(ir.data(), frames, r.sample_rate());
        if (res != native::Cab::LoadResult::Ok && res != native::Cab::LoadResult::Truncated) {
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

bool NativeChainRenderer::configure(Stage& st, const ProposalStep& step, double rate, std::string& error) {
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
    bool again = !st.prepared || st.rate != rate || st.reconf.size() != want.size();
    for (std::uint32_t i = 0; !again && i < d.param_count; ++i)
        again = d.params[i].reconfigures && st.reconf[i] != want[i];
    for (std::uint32_t i = 0; i < d.param_count; ++i) st.proc->set_param(i, want[i]);
    st.reconf = want;
    if (again) {
        if (!st.proc->prepare(rate, kRenderBlock, 1)) {
            error = "tonematch: plugin '" + step.plugin_id + "' refused a mono block of " + std::to_string(kRenderBlock);
            return false;
        }
        st.prepared = true;
        st.rate = rate;
        ++prepares_;
    } else {
        st.proc->reset();
    }
    return true;
}

bool NativeChainRenderer::run(Stage& st, std::vector<float>& signal, std::string& error) {
    const std::size_t n = signal.size();
    const std::size_t lat = st.proc->latency();
    std::vector<float> in(n + lat, 0.0f), out(n + lat, 0.0f);
    std::copy(signal.begin(), signal.end(), in.begin());
    for (std::size_t off = 0; off < in.size(); off += kRenderBlock) {
        const std::uint32_t frames = static_cast<std::uint32_t>(std::min<std::size_t>(kRenderBlock, in.size() - off));
        const float* ip[1] = {in.data() + off};
        float* op[1] = {out.data() + off};
        const native::AudioBuffers io{ip, op, nullptr, 1, 0, frames};
        st.proc->process(io, nullptr, 0, native::Transport{});
    }
    for (std::size_t i = lat; i < out.size(); ++i)
        if (!std::isfinite(out[i])) {
            error = "tonematch: plugin '" + st.plugin + "' produced a non-finite sample";
            return false;
        }
    std::copy(out.begin() + static_cast<std::ptrdiff_t>(lat), out.end(), signal.begin());
    return true;
}

bool NativeChainRenderer::render(const ChainProposal& chain, const MonoBuffer& di, MonoBuffer& out,
                                 std::string& error) {
    if (di.samples.empty()) {
        error = "tonematch: empty DI";
        return false;
    }
    std::vector<float> signal = di.samples;
    std::size_t pos = 0;
    for (const ProposalStep& step : chain.steps) {
        if (step.target != StepTarget::Track) continue;  // sends are not part of a tonematch render
        if (pos < stages_.size() && (stages_[pos]->plugin != step.plugin_id || stages_[pos]->resource != resource_of(step)))
            stages_.resize(pos);
        if (pos >= stages_.size()) {
            auto st = std::make_unique<Stage>();
            st->plugin = step.plugin_id;
            if (step.plugin_id == "eq") {
                st->proc = native::make_eq();
            } else if (step.plugin_id == "saturator") {
                st->proc = native::make_saturator();
            } else if (step.plugin_id == "cab") {
                auto c = native::make_cab();
                st->cab = c.get();
                st->proc = std::move(c);
            } else if (step.plugin_id == "amp") {
                auto a = native::make_amp();
                st->amp = a.get();
                st->proc = std::move(a);
            } else {
                error = "tonematch: no native processor '" + step.plugin_id + "' to render with";
                return false;
            }
            if (!load_resource(*st, step, error)) return false;
            stages_.push_back(std::move(st));
        }
        Stage& st = *stages_[pos];
        if (!configure(st, step, di.sample_rate, error) || !run(st, signal, error)) return false;
        ++pos;
    }
    stages_.resize(pos);
    out.sample_rate = di.sample_rate;
    out.samples = std::move(signal);
    return true;
}

}  // namespace sonora::analyze::tonematch
