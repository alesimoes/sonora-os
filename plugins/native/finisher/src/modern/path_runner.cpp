// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/finisher/modern/path_runner.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace sonora::finisher::modern {

namespace {

// Index of `id` in the kernel's table, or param_count.
std::uint32_t find_param(const native::Descriptor& d, const std::string& id) {
    for (std::uint32_t i = 0; i < d.param_count; ++i)
        if (id == d.params[i].id) return i;
    return d.param_count;
}

}  // namespace

bool PathRunner::build(const PathSpec& spec, PathFactory& factory, Path& path, std::string& error) const {
    if (spec.stages.empty() || spec.stages.size() > kMaxStages) {
        error = "path " + spec.id + ": needs 1 to 6 stages";
        return false;
    }
    for (const StageSpec& s : spec.stages) {
        auto p = factory.create(s.kind);
        if (p == nullptr) {
            error = "path " + spec.id + ": no kernel for stage kind " + s.kind;
            return false;
        }
        const native::Descriptor& d = p->descriptor();
        // Set before prepare(): a kernel's reconfiguring values (a
        // multiband's crossover phase, a saturator's oversampling) are
        // read there, and the latency they imply with them.
        for (const auto& kv : s.params) {
            const std::uint32_t i = find_param(d, kv.first);
            if (i == d.param_count) {
                error = "path " + spec.id + ": " + s.kind + " has no parameter " + kv.first;
                return false;
            }
            p->set_param(i, kv.second);
        }
        if (!p->prepare(rate_, max_frames_, channels_)) {
            error = "path " + spec.id + ": " + s.kind + " refused the layout";
            return false;
        }
        path.latency += p->latency();
        path.stages[path.stage_count++] = std::move(p);
    }
    if (path.latency > budget_) {
        error = "path " + spec.id + ": latency " + std::to_string(path.latency) + " exceeds the base's " +
                std::to_string(budget_);
        return false;
    }
    return true;
}

bool PathRunner::prepare(const PathSet& set, PathFactory& factory, double sample_rate, std::uint32_t max_frames,
                         std::uint32_t channels, std::uint32_t budget, std::string& error) {
    for (Path& p : paths_) p = Path{};
    count_ = 0;
    rate_ = sample_rate;
    max_frames_ = max_frames;
    channels_ = std::min<std::uint32_t>(channels, 2);
    budget_ = budget;
    if (set.paths.size() > kMaxPaths) {
        error = "at most 6 paths";
        return false;
    }
    if (channels_ == 0 || max_frames_ == 0) {
        error = "no channels or no frames";
        return false;
    }
    for (std::size_t i = 0; i < set.paths.size(); ++i) {
        Path& p = paths_[i];
        if (!build(set.paths[i], factory, p, error)) {
            for (Path& q : paths_) q = Path{};
            return false;
        }
        p.delay = budget_ - p.latency;
        for (std::uint32_t c = 0; c < channels_; ++c) p.ring[c].assign(std::max<std::uint32_t>(p.delay, 1), 0.0f);
    }
    count_ = set.paths.size();
    for (auto& w : work_) w.assign(max_frames_, 0.0f);
    return true;
}

void PathRunner::reset() noexcept {
    // Cleared now and asleep: a reset in Classic must not start a kernel.
    for (std::size_t i = 0; i < count_; ++i) {
        wake(paths_[i]);
        paths_[i].asleep = true;
    }
    land_gains();
}

void PathRunner::wake(Path& p) noexcept {
    for (std::size_t s = 0; s < p.stage_count; ++s) p.stages[s]->reset();
    for (std::uint32_t c = 0; c < channels_; ++c) std::fill(p.ring[c].begin(), p.ring[c].end(), 0.0f);
    p.ring_pos = 0;
    p.quiet = 0;
    p.asleep = false;
}

void PathRunner::set_gain(std::size_t p, float gain) noexcept {
    if (p < count_) paths_[p].target = std::isfinite(gain) ? std::max(gain, 0.0f) : 0.0f;
}

void PathRunner::land_gains() noexcept {
    for (std::size_t i = 0; i < count_; ++i) paths_[i].gain = paths_[i].target;
}

bool PathRunner::drained(const Path& p) noexcept {
    return p.gain == 0.0f && p.target == 0.0f && (p.asleep || p.quiet >= p.delay);
}

bool PathRunner::silent() const noexcept {
    for (std::size_t i = 0; i < count_; ++i)
        if (!drained(paths_[i])) return false;
    return true;
}

void PathRunner::run(Path& p, const float* const* in, float* const* out, std::uint32_t at,
                     std::uint32_t frames) noexcept {
    float* w[2] = {work_[0].data(), work_[channels_ > 1 ? 1 : 0].data()};
    for (std::uint32_t c = 0; c < channels_; ++c) std::memcpy(w[c], in[c] + at, frames * sizeof(float));
    const native::AudioBuffers io = {w, w, nullptr, channels_, 0, frames};
    const native::Transport transport;
    for (std::size_t s = 0; s < p.stage_count; ++s) p.stages[s]->process(io, nullptr, 0, transport);
    // A linear ramp across the block: the macros reach here already
    // smoothed per block, so this only removes the step between blocks.
    // Applied before the alignment delay, so a fade travels with the audio
    // it shapes: a waking path does not wait out the delay in silence and
    // then start at full gain.
    const float g0 = p.gain, g1 = p.target;
    const float step = (g1 - g0) / static_cast<float>(frames);
    const std::uint32_t n = p.delay;
    for (std::uint32_t c = 0; c < channels_; ++c) {
        float* ring = p.ring[c].data();
        std::uint32_t pos = p.ring_pos;
        for (std::uint32_t i = 0; i < frames; ++i) {
            // A kernel's fault must not reach the sum; the kernels' own
            // suites hold them finite, this is the last line.
            const float x = std::isfinite(w[c][i]) ? w[c][i] : 0.0f;
            const float g = i + 1 == frames ? g1 : g0 + step * static_cast<float>(i + 1);
            float y = g * x;
            if (n != 0) {
                const float v = y;
                y = ring[pos];
                ring[pos] = v;
                if (++pos == n) pos = 0;
            }
            out[c][at + i] += y;
        }
        if (c + 1 == channels_) p.ring_pos = pos;
    }
    p.gain = g1;
    // Counts the samples since the gain reached 0: the delay line still
    // holds the fade's tail until it has drained.
    p.quiet = g0 == 0.0f && g1 == 0.0f ? std::min(p.delay, p.quiet + std::min(frames, p.delay)) : 0;
}

void PathRunner::process(const float* const* in, float* const* out, std::uint32_t frames) noexcept {
    for (std::size_t i = 0; i < count_; ++i) {
        Path& p = paths_[i];
        if (drained(p)) {
            p.asleep = true;
            continue;
        }
        if (p.asleep) wake(p);
        for (std::uint32_t at = 0; at < frames;) {
            const std::uint32_t n = std::min(frames - at, max_frames_);
            run(p, in, out, at, n);
            at += n;
        }
    }
}

}  // namespace sonora::finisher::modern
