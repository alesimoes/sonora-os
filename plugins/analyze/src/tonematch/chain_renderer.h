// SPDX-License-Identifier: GPL-3.0-or-later
//
// The real ChainRenderer (ADR-0309 §4): the operator's DI through the
// proposal's steps on the track, in order, with the native processors of the
// plugin suite (eq, multiband, gate, transient, compressor, saturator, amp), the same code the host runs, driven
// the way a host does it on this thread, in blocks of 256. Offline only: it
// allocates, and it is never called from a `process`.
//
// - Latency is compensated stage by stage, so out[i] lines up with di[i]
//   whatever each processor reports (oversampling, the amp's resampler).
// - A parameter a step does not list is its default; a step's parameter that
//   the plugin does not have is an error naming it, so a profile that drifts
//   from a descriptor fails loudly.
// - Stages are kept between renders (a search renders hundreds of times): a
//   stage is prepared again only when the rate, a reconfiguring parameter or
//   a loaded file changes; otherwise the parameters are set (they jump, no
//   smoothing) and the state is reset, which is what a fresh instance gives
//   (test_tonematch_renderer.cpp holds the two to be bit-identical).
// - An amp's capture and a cabinet step's IR are files: `capture_id` /
//   `ir_id` are turned into paths by the resolvers. With none given, an id is
//   an error; an empty id is "no capture" (the amp passes the input) and "no
//   IR" (AS Amp with its head off plays its built-in response). "cab" steps
//   of older proposals still render.
#pragma once

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "sonora/analyze/tone_search.h"
#include "sonora/native/processor.h"

namespace sonora::native {
class Processor;
class Cab;
class Amp;
}  // namespace sonora::native
namespace sonora::ampcab {
struct NamModel;
}

namespace sonora::analyze::tonematch {

constexpr std::uint32_t kRenderBlock = 256;

using PathResolver = std::function<std::string(const std::string& id)>;

struct RenderResolvers {
    PathResolver capture_path;  // amp: id of a .nam capture -> file
    PathResolver ir_path;       // cabinet step: id of an impulse response -> WAV file
    // A processor the built-in list does not have (the reference FX pass adds
    // reverb and chorus without changing what tonematch may render). Null for
    // an unknown id; consulted only after the built-ins.
    std::function<std::unique_ptr<native::Processor>(const std::string& plugin)> extra_processor;
};

class NativeChainRenderer final : public ChainRenderer {
public:
    explicit NativeChainRenderer(RenderResolvers resolvers = {});
    ~NativeChainRenderer() override;

    bool render(const ChainProposal& chain, const MonoBuffer& di, MonoBuffer& out, std::string& error) override;

    // The signal before the last step when that step is `plugin`, kept by
    // render_planar() for a caller that compares it with what the step did
    // (the Master Assistant's gain-reduction meter).
    struct Tap {
        std::string plugin;
        std::vector<std::vector<float>> signal;
        bool taken = false;
    };

    // One generalised class serves both passes (ADR-0318 §5, not forked): the
    // mono tonematch render and the stereo Master Assistant render (eq,
    // multiband, imager, mastering). `channels` is one vector per channel,
    // all of one length, rendered in place at `rate`; latency is compensated
    // as in render(). `tap` may be null. `key`, when given, is the side-chain
    // every stage receives (Vocal Glue's ducking compressor, keyed by the
    // vocal); null: no side-chain.
    bool render_planar(const ChainProposal& chain, std::vector<std::vector<float>>& channels, double rate,
                       std::string& error, Tap* tap = nullptr,
                       const std::vector<std::vector<float>>* key = nullptr);

    // How many times a stage had to be prepared (a test reads it to see the
    // reuse working).
    int prepares() const { return prepares_; }

private:
    struct Stage;
    bool configure(Stage& st, const ProposalStep& step, double rate, std::uint32_t channels, std::string& error);
    bool load_resource(Stage& st, const ProposalStep& step, std::string& error);
    bool run(Stage& st, std::vector<std::vector<float>>& signal, const std::vector<std::vector<float>>* key,
             std::string& error);

    RenderResolvers resolvers_;
    std::vector<std::unique_ptr<Stage>> stages_;
    int prepares_ = 0;
};

}  // namespace sonora::analyze::tonematch
