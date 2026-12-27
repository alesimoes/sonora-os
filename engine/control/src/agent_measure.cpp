// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/agent_measure.h"

#include <algorithm>
#include <cmath>

#include "bounce_offline_loop.h"
#include "sonora/bounce.h"
#include "sonora/dsp/loudness.h"

namespace sonora {

namespace {

constexpr double kFloorDb = -200.0;
constexpr std::size_t kChunk = 512;

double to_db(double linear) { return linear > 0.0 ? 20.0 * std::log10(linear) : kFloorDb; }

class MeasureTarget final : public bounce_detail::OfflineTarget {
public:
    explicit MeasureTarget(MixMeasure& m) : m_(m) {}
    bool open(std::string&) override { return true; }
    void abandon() override {}
    bool add(const float* l, const float* r, std::size_t n, std::string&) override {
        m_.add(l, r, n);
        return true;
    }

private:
    MixMeasure& m_;
};

}  // namespace

MixMeasure::MixMeasure() = default;
MixMeasure::~MixMeasure() = default;

bool MixMeasure::prepare(uint32_t sample_rate) {
    meter_ = std::make_unique<dsp::LoudnessMeter>();
    sum_squares_ = 0.0;
    samples_ = 0;
    peak_ = 0.0f;
    return meter_->prepare(static_cast<double>(sample_rate), 2, nullptr, true);
}

void MixMeasure::add(const float* l, const float* r, std::size_t n) {
    for (std::size_t at = 0; at < n; at += kChunk) {
        const std::size_t count = std::min(kChunk, n - at);
        const float* in[2] = {l + at, r + at};
        meter_->process(in, static_cast<uint32_t>(count));
    }
    for (std::size_t i = 0; i < n; ++i) {
        sum_squares_ += static_cast<double>(l[i]) * l[i] + static_cast<double>(r[i]) * r[i];
        peak_ = std::max({peak_, std::fabs(l[i]), std::fabs(r[i])});
    }
    samples_ += 2 * n;
}

api::AgentMeasure MixMeasure::result() const {
    api::AgentMeasure m;
    m.integrated_lufs = meter_ ? meter_->integrated_lufs() : kFloorDb;
    m.true_peak_dbtp = meter_ ? meter_->true_peak_dbtp() : kFloorDb;
    const double rms = samples_ > 0 ? std::sqrt(sum_squares_ / static_cast<double>(samples_)) : 0.0;
    m.crest_db = rms > 0.0 ? to_db(peak_) - to_db(rms) : 0.0;
    return m;
}

AgentMeasureJob::~AgentMeasureJob() { cancel(); }

bool AgentMeasureJob::start(const model::Snapshot& staged, const std::string& session_dir,
                            std::shared_ptr<const OfflineInsertsEnv> inserts, std::string& why,
                            uint32_t declick_frames) {
    cancel();
    api::BounceOptions opts;
    opts.mode = api::BounceMode::Offline;
    bounce_detail::RangePlan range;
    if (!bounce_check(staged, opts, why, inserts.get()) || !bounce_detail::plan_range(staged, opts, range, why)) {
        why = std::string(api::kAgentPolicy) + ": measure.render: " + why;
        return false;
    }
    cancel_.store(false, std::memory_order_relaxed);
    done_.store(false, std::memory_order_relaxed);
    ok_ = false;
    why_.clear();
    worker_ = std::thread([this, snap = staged, session_dir, range, inserts, declick_frames]() {
        MixMeasure m;
        BounceHooks hooks;
        hooks.cancel = &cancel_;
        hooks.inserts = inserts.get();
        hooks.declick_frames = declick_frames;
        MeasureTarget target(m);
        std::string error;
        ok_ = m.prepare(snap.settings.sample_rate) &&
              bounce_detail::render_offline(snap, session_dir, range, hooks, target, error);
        if (ok_) out_ = m.result();
        else why_ = "agent: measure.render failed: " + (error.empty() ? "no meter" : error);
        done_.store(true, std::memory_order_release);
    });
    return true;
}

bool AgentMeasureJob::finished(bool& ok, api::AgentMeasure& out, std::string& why) {
    if (!worker_.joinable() || !done_.load(std::memory_order_acquire)) return false;
    worker_.join();
    ok = ok_;
    out = out_;
    why = why_;
    return true;
}

void AgentMeasureJob::cancel() {
    cancel_.store(true, std::memory_order_relaxed);
    if (worker_.joinable()) worker_.join();
}

}  // namespace sonora
