// SPDX-License-Identifier: GPL-3.0-or-later
#include <algorithm>
#include <cmath>
#include <memory>

#include "sonora/analyze/master2.h"
#include "sonora/dsp/loudness.h"

namespace sonora::analyze::master2 {

namespace {

constexpr std::uint32_t kBlock = 1024;
constexpr double kCloseLu = 0.2;  // the bar is 0.3
constexpr int kTries = 6;

std::uint32_t index_of(const std::string& id) {
    const native::Descriptor& d = native::mastering2_descriptor();
    for (std::uint32_t i = 0; i < d.param_count; ++i)
        if (id == d.params[i].id) return i;
    return d.param_count;
}

// The stage a parameter belongs to by its id ("s05_level"), or kStages.
std::uint32_t stage_of(const std::string& id) {
    if (id.size() < 4 || id[0] != 's' || id[3] != '_' || id[1] < '0' || id[1] > '9' || id[2] < '0' || id[2] > '9')
        return m2::kStages;
    const int n = (id[1] - '0') * 10 + (id[2] - '0');
    return n >= 1 && n <= int(m2::kStages) ? std::uint32_t(n - 1) : m2::kStages;
}

bool put(native::Processor& p, const Setting& s, std::string& error) {
    const std::uint32_t i = index_of(s.id);
    if (i == p.descriptor().param_count) {
        error = "the console has no parameter '" + s.id + "'";
        return false;
    }
    p.set_param(i, static_cast<float>(s.value));
    return true;
}

bool configure(native::Processor& p, const Request& r, const Plan& plan, std::string& error) {
    for (const Setting& s : r.present) {
        const std::uint32_t stage = stage_of(s.id);
        if (s.id != "quality" && (stage == m2::kStages || !r.manual[stage])) continue;
        if (!put(p, s, error)) return false;
    }
    for (std::uint32_t s = 0; s < m2::kStages; ++s) {
        const StagePlan& stage = plan.stage[s];
        if (stage.manual) continue;
        p.set_param(m2::stage_on(s), stage.on ? 1.0f : 0.0f);
        for (const Setting& v : stage.set)
            if (!put(p, v, error)) return false;
    }
    for (const Setting& s : plan.console)
        if (!put(p, s, error)) return false;
    std::string profile_error;
    if (p.state_data() != nullptr && !p.state_data()->load_data(m2::write_profile(plan.profile), profile_error)) {
        error = profile_error;
        return false;
    }
    return true;
}

double correlation_of(double lr, double ll, double rr) { return ll > 0.0 && rr > 0.0 ? lr / std::sqrt(ll * rr) : 1.0; }

}  // namespace

bool render(const StereoBuffer& in, const Request& r, const Plan& plan, StereoBuffer* out, Outcome& after,
            const Cancelled& cancelled, std::string& error) {
    const std::unique_ptr<native::Processor> console = native::make_mastering2();
    if (!configure(*console, r, plan, error)) return false;
    dsp::LoudnessMeter meter;
    if (!console->prepare(in.sample_rate, kBlock, 2) || !meter.prepare(in.sample_rate, 2)) {
        error = "the console does not run at this sample rate";
        return false;
    }
    const std::size_t latency = console->latency(), total = in.left.size();
    if (out != nullptr) {
        out->sample_rate = in.sample_rate;
        out->left.assign(total, 0.0f);
        out->right.assign(total, 0.0f);
    }
    std::vector<float> l(kBlock), rr(kBlock);
    native::Transport transport;
    transport.offline = true;
    double sum_lr = 0.0, sum_ll = 0.0, sum_rr = 0.0;
    for (std::size_t at = 0; at < total + latency; at += kBlock) {
        if (cancelled && cancelled()) return false;
        const auto frames = static_cast<std::uint32_t>(std::min<std::size_t>(kBlock, total + latency - at));
        for (std::uint32_t i = 0; i < frames; ++i) {
            const bool inside = at + i < total;
            l[i] = inside ? in.left[at + i] : 0.0f;
            rr[i] = inside ? in.right[at + i] : 0.0f;
        }
        const float* input[2] = {l.data(), rr.data()};
        float* output[2] = {l.data(), rr.data()};
        console->process({input, output, nullptr, 2, 0, frames}, nullptr, 0, transport);
        // The first `latency` samples are not the song yet.
        const std::uint32_t skip = at >= latency ? 0 : static_cast<std::uint32_t>(std::min<std::size_t>(frames, latency - at));
        const float* heard[2] = {l.data() + skip, rr.data() + skip};
        meter.process(heard, frames - skip);
        for (std::uint32_t i = skip; i < frames; ++i) {
            sum_lr += double(l[i]) * rr[i];
            sum_ll += double(l[i]) * l[i];
            sum_rr += double(rr[i]) * rr[i];
            if (out == nullptr) continue;
            out->left[at + i - latency] = l[i];
            out->right[at + i - latency] = rr[i];
        }
    }
    after.integrated_lufs = meter.integrated_lufs();
    after.true_peak_dbtp = meter.true_peak_dbtp();
    after.loudness_range_lu = meter.loudness_range_lu();
    after.peak_to_loudness = after.true_peak_dbtp - after.integrated_lufs;
    after.correlation = correlation_of(sum_lr, sum_ll, sum_rr);
    return true;
}

bool run(const StereoBuffer& in, const Request& r, Report& report, const Cancelled& cancelled, std::string& error) {
    error.clear();
    Report out;
    out.request = r;
    if (!measure(in, out.before, error)) return false;
    out.plan = decide(out.before, r);
    StagePlan& limiter = out.plan.stage[m2::kStageLimiter];
    double* drive = nullptr;
    for (Setting& s : limiter.set)
        if (s.id == "s13_drive") drive = &s.value;
    double low = 0.0, high = 24.0;
    for (int i = 0; i < kTries; ++i) {
        if (!render(in, r, out.plan, nullptr, out.after, cancelled, error)) return false;
        const double miss = r.target_lufs - out.after.integrated_lufs;
        if (drive == nullptr || std::fabs(miss) <= kCloseLu) break;
        // More drive is never quieter, so what is known brackets the answer;
        // near the ceiling a dB of drive gives less than a dB of loudness.
        (miss > 0.0 ? low : high) = *drive;
        double next = *drive + miss;
        if (next <= low || next >= high) next = 0.5 * (low + high);
        next = std::clamp(std::round(next * 10.0) / 10.0, 0.0, 24.0);
        if (next == *drive || i + 1 == kTries) break;
        *drive = next;
    }
    if (drive != nullptr) {
        for (m2::Reason& reason : limiter.reasons)
            if (reason.code == "reach_target") reason.figures[2] = *drive;
        for (m2::Reason& reason : out.plan.profile.reasons)
            if (reason.code == "reach_target") reason.figures[2] = *drive;
    }
    if (std::fabs(r.target_lufs - out.after.integrated_lufs) > 0.3)
        out.plan.fix_in_mix.push_back({m2::kStageLimiter, "target_missed", {r.target_lufs, out.after.integrated_lufs}});
    report = std::move(out);
    return true;
}

}  // namespace sonora::analyze::master2
