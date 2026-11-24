// SPDX-License-Identifier: GPL-3.0-or-later
#include "bounce_render.h"

namespace sonora::bounce_detail {

namespace {

// How often the hosts' sockets and latency words are looked at: a socket
// holds far more than this many blocks' worth of what a render host sends.
constexpr uint64_t kCheckEveryBlocks = 64;

}  // namespace

std::unique_ptr<OfflineRender> OfflineRender::start(const OfflineInsertsEnv& env, const model::Snapshot& snapshot,
                                                    const std::string& session_dir, std::string& error) {
    if (!env.make_factory || !env.timing) {
        error = "offline bounce cannot run plug-in inserts: plug-in hosting is not available";
        return nullptr;
    }
    std::unique_ptr<OfflineRender> r(new OfflineRender(env));
    std::string why;
    r->factory_ = env.make_factory(snapshot.settings.sample_rate, env.block_frames, why);
    if (!r->factory_) {
        error = "offline bounce cannot run plug-in inserts: " + why;
        return nullptr;
    }
    r->hosting_ = std::make_unique<RenderHosting>(env, *r->factory_, *env.timing);
    if (!r->hosting_->start(snapshot, session_dir, error)) return nullptr;
    r->runner_ = std::make_unique<RenderChainRunner>(r->hosting_->hosts(), env.block_frames);
    return r;
}

bool OfflineRender::before_block(std::string& error) {
    if (!runner_->await_all(*env_.timing)) {
        error = hosting_->describe(runner_->failure());
        return false;
    }
    if (++blocks_ % kCheckEveryBlocks == 0) {
        return hosting_->check(env_.timing->now_ns() / 1'000'000, error);
    }
    return true;
}

bool OfflineRender::after_block(std::string& error) const {
    if (!runner_->failed()) return true;
    error = hosting_->describe(runner_->failure());
    return false;
}

}  // namespace sonora::bounce_detail
