// SPDX-License-Identifier: GPL-3.0-or-later
#include "master_space.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <string>

namespace sonora::analyze::master {
namespace {

constexpr double kBoostMaxDb = 4.0;    // console tonal moves, plan "Search space"
constexpr double kCutMaxDb = 9.0;
constexpr double kCutThresholdDb = 1.0;  // a region this far above the curve gets a cut

ProposalStep make_step(const char* plugin) {
    ProposalStep s;
    s.target = StepTarget::Track;
    s.plugin_id = plugin;
    return s;
}

void put(ProposalStep& s, const std::string& id, double v) { s.params.push_back({id, v}); }

double clampd(double v, double lo, double hi) { return std::min(hi, std::max(lo, v)); }

struct Region {
    int first = 0, last = 0;
    double peak = 0.0;
    double centre_hz = 0.0;
};

// Runs of valid bands more than kCutThresholdDb above the curve, strongest
// first. The centre is weighted by the excess so a bell lands on the hump.
std::vector<Region> excess_regions(const MasterDiagnosis& d) {
    std::vector<Region> out;
    int b = 0;
    while (b < kThirdOctaveBands) {
        if (!d.band_valid[b] || d.deviation_db[b] <= kCutThresholdDb) {
            ++b;
            continue;
        }
        Region r;
        r.first = b;
        double wsum = 0.0, lsum = 0.0;
        while (b < kThirdOctaveBands && d.band_valid[b] && d.deviation_db[b] > kCutThresholdDb) {
            const double w = d.deviation_db[b];
            r.peak = std::max(r.peak, w);
            wsum += w;
            lsum += w * std::log2(kThirdOctaveHz[b]);
            ++b;
        }
        r.last = b - 1;
        r.centre_hz = std::exp2(lsum / wsum);
        out.push_back(r);
    }
    std::sort(out.begin(), out.end(), [](const Region& a, const Region& b) { return a.peak > b.peak; });
    return out;
}

// The frequency of the deepest valid band below the curve in [lo_hz, hi_hz]
// weighted by its depth; `fallback` when nothing is below it.
double deficit_centre(const MasterDiagnosis& d, double lo_hz, double hi_hz, double fallback) {
    double wsum = 0.0, lsum = 0.0;
    for (int b = 0; b < kThirdOctaveBands; ++b)
        if (d.band_valid[b] && kThirdOctaveHz[b] >= lo_hz && kThirdOctaveHz[b] <= hi_hz && d.deviation_db[b] < -0.5) {
            wsum += -d.deviation_db[b];
            lsum += -d.deviation_db[b] * std::log2(kThirdOctaveHz[b]);
        }
    return wsum > 0.0 ? std::exp2(lsum / wsum) : fallback;
}

// A boost the console can give for a group of bands below the curve: the
// depth the deficient bands are at (weighted by depth, so a few deep bands
// are not averaged away by neutral ones), scaled by the share of the group
// that is deficient (a square root, so a deep notch in a wide group is not
// filled as if the whole group were low).
double boost_for(const MasterDiagnosis& d, double lo_hz, double hi_hz) {
    double deficit = 0.0, weighted = 0.0;
    int n = 0, low = 0;
    for (int b = 0; b < kThirdOctaveBands; ++b) {
        if (!d.band_valid[b] || kThirdOctaveHz[b] < lo_hz || kThirdOctaveHz[b] > hi_hz) continue;
        ++n;
        if (d.deviation_db[b] >= -0.5) continue;
        ++low;
        deficit += -d.deviation_db[b];
        weighted += d.deviation_db[b] * d.deviation_db[b];
    }
    if (n == 0 || low == 0) return 0.0;
    return std::min(kBoostMaxDb, weighted / deficit * std::sqrt(double(low) / double(n)));
}

ProposalStep eq_seed(const SeedInputs& in, double output_db) {
    ProposalStep s = make_step("eq");
    put(s, "output", output_db);
    if (in.extras.sub_db > -6.0) {  // sub-bass as strong as the bass: clear it
        put(s, "hpf_on", 1.0);
        put(s, "hpf_freq", 25.0);
        put(s, "hpf_slope", 3.0);  // 24 dB/oct
    }
    const std::vector<Region> regions = excess_regions(in.before);
    for (int k = 0; k < kMaxCuts && k < static_cast<int>(regions.size()); ++k) {
        const Region& r = regions[std::size_t(k)];
        const double width_oct = std::max(1, r.last - r.first + 1) / 3.0;
        const std::string p = "bell" + std::to_string(k + 1);
        put(s, p + "_on", 1.0);
        put(s, p + "_freq", clampd(r.centre_hz, 40.0, 12000.0));
        put(s, p + "_gain", -std::min(kCutMaxDb, 0.9 * r.peak));
        put(s, p + "_q", clampd(1.4 / width_oct, 0.8, 8.0));
    }
    return s;
}

ProposalStep multiband_seed(const ExtraMeasures& x) {
    ProposalStep s = make_step("multiband");
    put(s, "bands", 0.0);  // 3 bands
    put(s, "phase", 0.0);  // minimum phase: no latency, no pre-ring
    put(s, "x1", 200.0);
    put(s, "x2", 2000.0);
    const double floor = *std::min_element(x.spread_db.begin(), x.spread_db.end());
    for (int k = 0; k < 3; ++k) {
        const bool swings = x.spread_db[std::size_t(k)] > 6.0 && x.spread_db[std::size_t(k)] > floor + 3.0;
        const std::string p = "b" + std::to_string(k + 1);
        put(s, p + "_threshold", swings ? -24.0 : -12.0);
        put(s, p + "_ratio", swings ? 1.8 : 1.0);
        put(s, p + "_attack", 30.0);
        put(s, p + "_release", 250.0);
    }
    return s;
}

ProposalStep imager_seed(const MasterDiagnosis& d) {
    ProposalStep s = make_step("imager");
    // Mono bass when the low end carries real side energy: side at -18 dB
    // re mid (1.6 % of the energy) is an ordinary mix and is left alone; past
    // -12 dB the bass is wide enough to matter on a mono sum or a club system.
    const double low = d.low_side_db > -12.0 ? 20.0 : d.low_side_db > -18.0 ? 50.0 : 100.0;
    put(s, "low_xover", 120.0);
    put(s, "high_xover", 4000.0);
    put(s, "width_low", low);
    put(s, "width_mid", 100.0);
    put(s, "width_high", 100.0);
    return s;
}

ProposalStep console_seed(const SeedInputs& in, double gain_db) {
    const MasterDiagnosis& d = in.before;
    ProposalStep s = make_step("mastering");
    put(s, "low_gain", boost_for(d, 40.0, 125.0));
    put(s, "lowmid_freq", clampd(deficit_centre(d, 160.0, 400.0, 300.0), 150.0, 600.0));
    put(s, "lowmid_gain", boost_for(d, 160.0, 400.0));
    put(s, "highmid_freq", clampd(deficit_centre(d, 2500.0, 8000.0, 3000.0), 2000.0, 8000.0));
    put(s, "highmid_gain", boost_for(d, 2500.0, 8000.0));
    put(s, "high_gain", boost_for(d, 8000.0, 16000.0));
    // Glue only a dynamic mix (the ADR-0046 dynamics rule: PLR above 14 dB),
    // from 4 dB above the programme loudness; a dense mix is left at 0 dB, a
    // threshold the compressor never reaches.
    const bool dynamic = d.plr_db > 14.0;
    put(s, "comp_threshold", dynamic ? clampd(d.integrated_lufs + 4.0, -40.0, 0.0) : 0.0);
    put(s, "comp_ratio", 2.0);
    put(s, "comp_mix", 100.0);
    put(s, "sat_drive", 6.0);
    put(s, "sat_mix", 0.0);
    put(s, "width", 100.0);
    put(s, "gain", gain_db);
    put(s, "ceiling", in.target.ceiling_dbtp);
    put(s, "limit_release", 100.0);
    put(s, "target_lufs", clampd(in.target.lufs, -24.0, -6.0));
    put(s, "auto_level", 0.0);
    put(s, "latency", 1.0);  // true-peak look-ahead: the ceiling is in dBTP
    return s;
}

}  // namespace

ProposalParam* find_param(ProposalStep& step, const char* id) {
    for (auto& p : step.params)
        if (p.id == id) return &p;
    return nullptr;
}

const ProposalParam* find_param(const ProposalStep& step, const char* id) {
    for (const auto& p : step.params)
        if (p.id == id) return &p;
    return nullptr;
}

ProposalStep* find_step(ChainProposal& chain, const char* plugin) {
    for (auto& s : chain.steps)
        if (s.plugin_id == plugin) return &s;
    return nullptr;
}

const ProposalStep* find_step(const ChainProposal& chain, const char* plugin) {
    for (const auto& s : chain.steps)
        if (s.plugin_id == plugin) return &s;
    return nullptr;
}

ChainProposal build_seed(const SeedInputs& in) {
    // The level move the chain must make, split between the eq's output and
    // the console's gain (both ahead of the limiter) when it is past +-12 dB.
    const double move = clampd(in.target.lufs - in.before.integrated_lufs, -kEqOutputMaxDb - kConsoleGainMaxDb,
                               kEqOutputMaxDb + kConsoleGainMaxDb);
    const double console = clampd(move, -kConsoleGainMaxDb, kConsoleGainMaxDb);
    ChainProposal c;
    c.steps.push_back(eq_seed(in, move - console));
    c.steps.push_back(multiband_seed(in.extras));
    c.steps.push_back(imager_seed(in.before));
    c.steps.push_back(console_seed(in, console));
    return c;
}

namespace {

struct Range {
    const char* id;
    double lo, hi;
    bool log;
};

// What the search may move, per plugin. Frequencies are limited around the
// seed below; the rest are the bounds of the plan's search space.
constexpr Range kEqRanges[] = {{"gain", -9.0, 0.0, false}, {"q", 0.7, 8.0, true}};
constexpr Range kMultibandRanges[] = {{"threshold", -40.0, -6.0, false}, {"ratio", 1.0, 3.0, false}};
constexpr Range kImagerRanges[] = {{"width_low", 0.0, 100.0, false}, {"low_xover", 60.0, 250.0, true},
                                   {"width_mid", 85.0, 115.0, false}, {"width_high", 85.0, 115.0, false}};
constexpr Range kConsoleRanges[] = {
    {"low_gain", -kBoostMaxDb, kBoostMaxDb, false},    {"lowmid_freq", 150.0, 600.0, true},
    {"lowmid_gain", -kBoostMaxDb, kBoostMaxDb, false}, {"highmid_freq", 2000.0, 8000.0, true},
    {"highmid_gain", -kBoostMaxDb, kBoostMaxDb, false}, {"high_gain", -kBoostMaxDb, kBoostMaxDb, false},
    {"comp_threshold", -40.0, 0.0, false},             {"sat_mix", 0.0, 30.0, false},
    {"gain", -kConsoleGainMaxDb, kConsoleGainMaxDb, false}, {"limit_release", 30.0, 300.0, true}};

bool ends_with(const std::string& s, const char* suffix) {
    const std::size_t n = std::strlen(suffix);
    return s.size() >= n && s.compare(s.size() - n, n, suffix) == 0;
}

// The bound of a parameter, nullptr when it is fixed.
bool range_of(const ProposalStep& step, const ProposalParam& p, MasterDim& d) {
    auto from_table = [&](const Range* t, std::size_t n, const std::string& key) {
        for (std::size_t i = 0; i < n; ++i)
            if (key == t[i].id) {
                d.lo = t[i].lo;
                d.hi = t[i].hi;
                d.log = t[i].log;
                return true;
            }
        return false;
    };
    if (step.plugin_id == "eq") {
        if (p.id.rfind("bell", 0) != 0) return false;
        if (ends_with(p.id, "_freq")) {  // half an octave either side of the hump
            d.lo = std::max(40.0, p.value / 1.42);
            d.hi = std::min(12000.0, p.value * 1.42);
            d.log = true;
            return true;
        }
        const std::string key = p.id.substr(p.id.find('_') + 1);
        return from_table(kEqRanges, 2, key);
    }
    if (step.plugin_id == "multiband") {
        if (p.id.size() < 4 || p.id[0] != 'b') return false;
        return from_table(kMultibandRanges, 2, p.id.substr(3));
    }
    if (step.plugin_id == "imager") return from_table(kImagerRanges, 4, p.id);
    if (step.plugin_id == "mastering") return from_table(kConsoleRanges, 10, p.id);
    return false;
}

}  // namespace

// The multiband and the imager are searched only where the seed found a
// reason for them (a band whose level swings, a wide low end): nothing in the
// objective rewards moving them otherwise, and every candidate would pay for
// rendering them. Left where the seed put them they are neutral and pruned.
bool searched(const ProposalStep& s, const ProposalParam& p) {
    if (s.plugin_id == "multiband") {
        for (int k = 1; k <= 3; ++k) {
            const ProposalParam* r = find_param(s, ("b" + std::to_string(k) + "_ratio").c_str());
            if (r && r->value > 1.02) return true;
        }
        return false;
    }
    if (s.plugin_id == "imager") {
        const ProposalParam* w = find_param(s, "width_low");
        return w && w->value < 99.5 && (p.id == "width_low" || p.id == "low_xover");
    }
    return true;
}

std::vector<MasterDim> master_dims(const ChainProposal& seed) {
    std::vector<MasterDim> dims;
    for (std::size_t s = 0; s < seed.steps.size(); ++s)
        for (std::size_t q = 0; q < seed.steps[s].params.size(); ++q) {
            MasterDim d;
            d.step = s;
            d.param = q;
            if (searched(seed.steps[s], seed.steps[s].params[q]) &&
                range_of(seed.steps[s], seed.steps[s].params[q], d) && d.hi > d.lo)
                dims.push_back(d);
        }
    return dims;
}

std::vector<double> encode_point(const std::vector<MasterDim>& dims, const ChainProposal& chain) {
    std::vector<double> u;
    for (const MasterDim& d : dims) {
        const double v = clampd(chain.steps[d.step].params[d.param].value, d.lo, d.hi);
        u.push_back(d.log ? std::log(v / d.lo) / std::log(d.hi / d.lo) : (v - d.lo) / (d.hi - d.lo));
    }
    return u;
}

ChainProposal decode_point(const std::vector<MasterDim>& dims, const ChainProposal& seed,
                           const std::vector<double>& u) {
    ChainProposal c = seed;
    c.residuals.clear();
    for (std::size_t i = 0; i < dims.size(); ++i) {
        const MasterDim& d = dims[i];
        const double t = clampd(u[i], 0.0, 1.0);
        c.steps[d.step].params[d.param].value = d.log ? d.lo * std::pow(d.hi / d.lo, t) : d.lo + t * (d.hi - d.lo);
    }
    return c;
}

namespace {

bool step_is_neutral(const ProposalStep& s) {
    auto value = [&](const char* id, double fallback) {
        const ProposalParam* p = find_param(s, id);
        return p ? p->value : fallback;
    };
    if (s.plugin_id == "eq") {
        if (std::fabs(value("output", 0.0)) > 0.05 || value("hpf_on", 0.0) > 0.5) return false;
        for (int k = 1; k <= 4; ++k)
            if (value(("bell" + std::to_string(k) + "_on").c_str(), 0.0) > 0.5 &&
                std::fabs(value(("bell" + std::to_string(k) + "_gain").c_str(), 0.0)) > 0.05)
                return false;
        return true;
    }
    if (s.plugin_id == "multiband") {
        for (int k = 1; k <= 3; ++k)
            if (value(("b" + std::to_string(k) + "_ratio").c_str(), 1.0) > 1.02) return false;
        return true;
    }
    if (s.plugin_id == "imager")
        return value("width_low", 100.0) > 99.5 && std::fabs(value("width_mid", 100.0) - 100.0) < 0.5 &&
               std::fabs(value("width_high", 100.0) - 100.0) < 0.5;
    return false;
}

// An eq bell at 0 dB is dropped from the step too, so the saved chain lists
// only what moves.
ProposalStep without_idle_bells(const ProposalStep& s) {
    if (s.plugin_id != "eq") return s;
    ProposalStep o = s;
    o.params.clear();
    for (const ProposalParam& p : s.params) {
        const bool bell = p.id.rfind("bell", 0) == 0;
        if (bell) {
            const std::string prefix = p.id.substr(0, p.id.find('_'));
            const ProposalParam* g = find_param(s, (prefix + "_gain").c_str());
            if (g && std::fabs(g->value) <= 0.05) continue;
        }
        o.params.push_back(p);
    }
    return o;
}

}  // namespace

ChainProposal prune_neutral(const ChainProposal& chain) {
    ChainProposal out;
    out.residuals = chain.residuals;
    for (const ProposalStep& s : chain.steps) {
        if (s.plugin_id != "mastering" && step_is_neutral(s)) continue;
        out.steps.push_back(without_idle_bells(s));
    }
    return out;
}

ChainProposal with_gain_delta(const ChainProposal& chain, double delta_db) {
    ChainProposal c = chain;
    c.residuals.clear();
    ProposalStep* con = find_step(c, "mastering");
    if (!con) return c;
    ProposalParam* g = find_param(*con, "gain");
    if (!g) return c;
    const double want = g->value + delta_db;
    g->value = clampd(want, -kConsoleGainMaxDb, kConsoleGainMaxDb);
    const double spill = want - g->value;
    if (std::fabs(spill) < 1e-9) return c;
    ProposalStep* eq = find_step(c, "eq");
    if (!eq) {
        ProposalStep s = make_step("eq");
        c.steps.insert(c.steps.begin(), s);
        eq = &c.steps.front();
    }
    ProposalParam* out = find_param(*eq, "output");
    if (!out) {
        eq->params.push_back({"output", 0.0});
        out = &eq->params.back();
    }
    out->value = clampd(out->value + spill, -kEqOutputMaxDb, kEqOutputMaxDb);
    return c;
}

}  // namespace sonora::analyze::master
