// SPDX-License-Identifier: GPL-3.0-or-later
//
// The three slots of the reference FX search (plan ai.reference_fx_analysis
// §5.3): chorus for the delayed copy, imager for the width, reverb for the
// tail. Tolerances are the plan's §7 table: decay within 10 %, correlation
// 0.05, side/mid 1.5 dB per region, delay 1 ms, chorus rate 20 % and depth
// 25 %. Delay and dynamics have no slot yet (no descriptor for them on main).
#include <algorithm>
#include <cmath>

#include "refx_slot.h"
#include "refx_sources.h"

namespace sonora::analyze::refx {

namespace {

constexpr double kDecayTol = 0.10, kCorrTol = 0.05, kSideMidTolDb = 1.5, kDelayTolMs = 1.0;
constexpr double kRateTol = 0.20, kDepthTol = 0.25;

void add(std::vector<Term>& out, const char* name, double target, double got, double tolerance) {
    out.push_back({name, target, got, std::fabs(target - got) / tolerance});
}

// -----------------------------------------------------------------------
// Reverb: decay (mid band), low and high decay as multiples of it.
class ReverbSlot final : public Slot {
public:
    RefxKind kind() const override { return RefxKind::Reverb; }
    const char* plugin_id() const override { return "reverb"; }
    const std::vector<ParamSpec>& specs() const override { return specs_; }
    std::vector<RefxParam> fixed(bool measuring) const override {
        // Wet-only while measuring: with the dry in, a burst's own end is the
        // top of the decay curve and hides the tail's slope. In the chain the
        // wet sits at 20 % (about 14 dB under the dry), inside the -10 dB limit.
        return {{"predelay", 10.0}, {"size", 70.0},  {"low_cut", 150.0}, {"high_cut", 20000.0},
                {"width", 100.0},   {"mix", measuring ? 100.0 : 20.0}};
    }
    std::vector<double> start(const RefxEffect& t) const override {
        const double mid = param_or(t, "decay_s_1k", 1.5);
        const double lo = param_or(t, "decay_s_250", mid), hi = param_or(t, "decay_s_4k", mid);
        return {clamp_to(specs_[0], mid), clamp_to(specs_[1], lo / mid), clamp_to(specs_[2], hi / mid)};
    }
    RefxStereo neutral_source(double rate, long long seed) const override { return burst_train(rate, seed); }
    bool compare(const RefxEffect& t, const RefxEffect& g, std::vector<Term>& out) const override {
        const RefxParam* t1k = find_param(t, "decay_s_1k");
        const RefxParam* g1k = find_param(g, "decay_s_1k");
        if (!t1k || !g1k || !(t1k->value > 0.0) || !(g1k->value > 0.0)) return false;
        for (const char* id : {"decay_s_250", "decay_s_500", "decay_s_1k", "decay_s_2k", "decay_s_4k"}) {
            const RefxParam* a = find_param(t, id);
            const RefxParam* b = find_param(g, id);
            if (!a || !b || !(a->value > 0.0) || !(b->value > 0.0)) continue;
            out.push_back({id, a->value, b->value, std::fabs(std::log(a->value / b->value)) / std::log1p(kDecayTol)});
        }
        return true;
    }
    const char* limit() const override { return "a decay this long or short in every band at once"; }

private:
    std::vector<ParamSpec> specs_ = {{"decay", 0.2, 20.0, true}, {"low_ratio", 0.5, 2.0, true}, {"high_ratio", 0.1, 1.0, true}};
};

// -----------------------------------------------------------------------
// Modulation: one voice of our chorus, a delayed copy that sweeps.
class ChorusSlot final : public Slot {
public:
    RefxKind kind() const override { return RefxKind::Modulation; }
    const char* plugin_id() const override { return "chorus"; }
    const std::vector<ParamSpec>& specs() const override { return specs_; }
    std::vector<RefxParam> fixed(bool) const override {
        return {{"voices", 1.0}, {"spread", 0.0}, {"feedback", 0.0}, {"shape", 0.0}, {"mix", 50.0}};
    }
    std::vector<double> start(const RefxEffect& t) const override {
        return {clamp_to(specs_[0], param_or(t, "delay_ms", 8.0)), clamp_to(specs_[1], param_or(t, "depth_ms", 1.0)),
                clamp_to(specs_[2], param_or(t, "rate_hz", 0.5))};
    }
    RefxStereo neutral_source(double rate, long long seed) const override { return steady_noise(rate, seed); }
    bool compare(const RefxEffect& t, const RefxEffect& g, std::vector<Term>& out) const override {
        if (!find_param(t, "delay_ms") || !find_param(g, "delay_ms")) return false;
        add(out, "delay_ms", param_or(t, "delay_ms", 0.0), param_or(g, "delay_ms", 0.0), kDelayTolMs);
        const double td = param_or(t, "depth_ms", 0.0), tr = param_or(t, "rate_hz", 0.0);
        // A relative tolerance with a floor: a reference with a nearly still
        // copy has no rate to be 20 % off.
        add(out, "depth_ms", td, param_or(g, "depth_ms", 0.0), std::max(kDepthTol * td, 0.25));
        add(out, "rate_hz", tr, param_or(g, "rate_hz", 0.0), std::max(kRateTol * tr, 0.1));
        return true;
    }
    const char* limit() const override { return "a modulated copy with this delay, depth and rate (chorus depth limit)"; }

private:
    std::vector<ParamSpec> specs_ = {{"delay", 1.0, 30.0, false}, {"depth", 0.0, 10.0, false}, {"rate", 0.05, 10.0, true}};
};

// -----------------------------------------------------------------------
// Width: our imager's three side gains, read against a unit-width source.
class WidthSlot final : public Slot {
public:
    RefxKind kind() const override { return RefxKind::Width; }
    const char* plugin_id() const override { return "imager"; }
    const std::vector<ParamSpec>& specs() const override { return specs_; }
    std::vector<RefxParam> fixed(bool) const override { return {{"low_xover", 250.0}, {"high_xover", 4000.0}}; }
    std::vector<double> start(const RefxEffect& t) const override {
        std::vector<double> v;
        for (std::size_t i = 0; i < specs_.size(); ++i)
            v.push_back(clamp_to(specs_[i], 100.0 * std::pow(10.0, param_or(t, kSideMid[i], 0.0) / 20.0)));
        return v;
    }
    RefxStereo neutral_source(double rate, long long seed) const override { return wide_noise(rate, seed); }
    bool compare(const RefxEffect& t, const RefxEffect& g, std::vector<Term>& out) const override {
        if (!find_param(t, "correlation") || !find_param(g, "correlation")) return false;
        add(out, "correlation", param_or(t, "correlation", 0.0), param_or(g, "correlation", 0.0), kCorrTol);
        for (const char* id : kSideMid)
            if (find_param(t, id) && find_param(g, id))
                add(out, id, param_or(t, id, 0.0), param_or(g, id, 0.0), kSideMidTolDb);
        return true;
    }
    const char* limit() const override { return "this stereo image from a source with no side content (the imager only scales the side)"; }

private:
    static constexpr const char* kSideMid[3] = {"side_mid_db_low", "side_mid_db_mid", "side_mid_db_high"};
    std::vector<ParamSpec> specs_ = {{"width_low", 0.0, 200.0, false}, {"width_mid", 0.0, 200.0, false}, {"width_high", 0.0, 200.0, false}};
};

}  // namespace

std::vector<std::unique_ptr<Slot>> make_slots() {
    std::vector<std::unique_ptr<Slot>> s;
    s.push_back(std::make_unique<ChorusSlot>());
    s.push_back(std::make_unique<WidthSlot>());
    s.push_back(std::make_unique<ReverbSlot>());
    return s;
}

}  // namespace sonora::analyze::refx
