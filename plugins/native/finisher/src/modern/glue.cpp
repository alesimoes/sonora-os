// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/finisher/modern/glue.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "sonora/finisher/classic/json_reader.h"

namespace sonora::finisher::modern {

namespace {

using detail::Reader;

constexpr double kProgrammeSeconds = 3.0;
constexpr double kThresholdStepDb = 0.25;  // the kernel smooths; a smaller move is not worth a call
constexpr const char* kBusKind = "org.sonora.mixbus";

}  // namespace

bool parse_glue_block(const json::Value& block, GlueSpec& out, std::string& error) {
    Reader r("glue");
    out = GlueSpec{};
    if (!block.is_object() || !r.only(block, {"threshold_rel_db", "stages"}, "the glue block")) {
        error = r.error.empty() ? "glue: the block is not an object" : r.error;
        return false;
    }
    const json::Value* stages = r.array(block, "stages");
    if (stages == nullptr || !r.number(block, "threshold_rel_db", out.threshold_rel_db)) {
        error = r.error;
        return false;
    }
    if (stages->items().empty() || stages->items().size() > kMaxGlueStages) {
        error = "glue: needs 1 to 3 stages";
        return false;
    }
    if (!std::isfinite(out.threshold_rel_db) || std::fabs(out.threshold_rel_db) > 30.0) {
        error = "glue: threshold_rel_db is not within +-30 dB";
        return false;
    }
    for (const json::Value& s : stages->items()) {
        if (!s.is_object() || !r.only(s, {"kind", "params"}, "a glue stage")) {
            error = r.error.empty() ? "glue: a stage is not an object" : r.error;
            return false;
        }
        StageSpec spec;
        const json::Value* params = s.find("params");
        if (!r.text(s, "kind", spec.kind) || params == nullptr || !params->is_object()) {
            error = r.error.empty() ? "glue: a stage needs kind and params" : r.error;
            return false;
        }
        for (const auto& kv : params->members()) {
            double v = 0.0;
            if (!kv.second.to_double(v) || !std::isfinite(v)) {
                error = "glue: parameter " + kv.first + " is not a finite number";
                return false;
            }
            spec.params.emplace_back(kv.first, static_cast<float>(v));
        }
        out.stages.push_back(std::move(spec));
    }
    out.present = true;
    return true;
}

bool GlueStage::prepare(const GlueSpec& spec, PathFactory& factory, double sample_rate, std::uint32_t max_frames,
                        std::uint32_t channels, std::string& error) {
    for (auto& s : stages_) s.reset();
    count_ = 0;
    bus_stage_ = kMaxGlueStages;
    amount_ = 0.0f;
    asleep_ = true;
    if (!spec.present) return true;
    channels_ = std::min<std::uint32_t>(channels, 2);
    max_frames_ = max_frames;
    rate_ = sample_rate;
    rel_db_ = spec.threshold_rel_db;
    if (channels_ == 0 || max_frames_ == 0 || spec.stages.size() > kMaxGlueStages) {
        error = "glue: no channels, no frames or too many stages";
        return false;
    }
    for (std::size_t i = 0; i < spec.stages.size(); ++i) {
        const StageSpec& st = spec.stages[i];
        auto p = factory.create(st.kind);
        if (p == nullptr) {
            error = "glue: no kernel for stage kind " + st.kind;
            return false;
        }
        const native::Descriptor& d = p->descriptor();
        auto index_of = [&](const std::string& id) {
            for (std::uint32_t k = 0; k < d.param_count; ++k)
                if (id == d.params[k].id) return k;
            return d.param_count;
        };
        for (const auto& kv : st.params) {
            const std::uint32_t k = index_of(kv.first);
            if (k == d.param_count) {
                error = "glue: " + st.kind + " has no parameter " + kv.first;
                return false;
            }
            p->set_param(k, kv.second);
        }
        if (st.kind == kBusKind) {
            bus_stage_ = i;
            threshold_index_ = index_of("threshold");
            if (threshold_index_ == d.param_count) {
                error = "glue: the bus compressor has no threshold";
                return false;
            }
        }
        if (!p->prepare(sample_rate, max_frames, channels_)) {
            error = "glue: " + st.kind + " refused the layout";
            return false;
        }
        if (p->latency() != 0) {
            error = "glue: " + st.kind + " reports latency; the stage must add none";
            return false;
        }
        stages_[i] = std::move(p);
    }
    count_ = spec.stages.size();
    for (auto& v : dry_) v.assign(max_frames_, 0.0f);
    for (auto& v : wet_) v.assign(max_frames_, 0.0f);
    reset();
    return true;
}

void GlueStage::reset() noexcept {
    for (std::size_t i = 0; i < count_; ++i) stages_[i]->reset();
    mean_square_ = 0.0;
    programme_db_ = -60.0;
    applied_db_ = 1000.0;
    amount_ = 0.0f;
    asleep_ = true;
}

// A slow RMS of the input; the compressor's threshold sits `rel_db_` above it.
void GlueStage::follow_level(const float* const* io, std::uint32_t frames) noexcept {
    double sum = 0.0;
    for (std::uint32_t c = 0; c < channels_; ++c)
        for (std::uint32_t i = 0; i < frames; ++i) sum += static_cast<double>(io[c][i]) * io[c][i];
    const double ms = sum / (static_cast<double>(frames) * channels_);
    const double a = std::exp(-static_cast<double>(frames) / (kProgrammeSeconds * rate_));
    mean_square_ = a * mean_square_ + (1.0 - a) * (std::isfinite(ms) ? ms : 0.0);
    programme_db_ = std::max(-60.0, 10.0 * std::log10(mean_square_ + 1e-12));
    if (bus_stage_ == kMaxGlueStages) return;
    const double want = std::clamp(programme_db_ + rel_db_, -40.0, 0.0);
    if (std::fabs(want - applied_db_) >= kThresholdStepDb) {
        stages_[bus_stage_]->set_param(threshold_index_, static_cast<float>(want));
        applied_db_ = want;
    }
}

void GlueStage::process(float* const* io, std::uint32_t frames, float amount) noexcept {
    if (count_ == 0 || frames == 0) return;
    const float target = std::isfinite(amount) ? std::clamp(amount, 0.0f, 1.0f) : 0.0f;
    if (target == 0.0f && amount_ == 0.0f) {
        asleep_ = true;  // bypassed to the bit; the kernels wake clean
        return;
    }
    if (asleep_) {
        for (std::size_t i = 0; i < count_; ++i) stages_[i]->reset();
        asleep_ = false;
    }
    for (std::uint32_t at = 0; at < frames;) {
        const std::uint32_t n = std::min(frames - at, max_frames_);
        float* w[2] = {wet_[0].data(), wet_[channels_ > 1 ? 1 : 0].data()};
        const float* in[2] = {io[0] + at, io[channels_ > 1 ? 1 : 0] + at};
        for (std::uint32_t c = 0; c < channels_; ++c) std::memcpy(w[c], in[c], n * sizeof(float));
        follow_level(in, n);
        const native::AudioBuffers bufs = {w, w, nullptr, channels_, 0, n};
        const native::Transport transport;
        for (std::size_t s = 0; s < count_; ++s) stages_[s]->process(bufs, nullptr, 0, transport);
        const float step = (target - amount_) / static_cast<float>(n);
        for (std::uint32_t c = 0; c < channels_; ++c) {
            float g = amount_;
            for (std::uint32_t i = 0; i < n; ++i) {
                g = i + 1 == n ? target : g + step;
                const float y = std::isfinite(w[c][i]) ? w[c][i] : in[c][i];
                io[c][at + i] += g * (y - in[c][i]);
            }
        }
        amount_ = target;
        at += n;
    }
}

}  // namespace sonora::finisher::modern
