// SPDX-License-Identifier: GPL-3.0-or-later
#include "loudness/balance_shares.h"

#include <cmath>

namespace sonora::ui {

namespace {

std::vector<spectral_match::Curve> powers(const BalanceSpan& span) {
    std::vector<spectral_match::Curve> out;
    out.reserve(span.sources.size());
    for (const BalanceSpan::Source& s : span.sources) out.push_back(s.power);
    return out;
}

std::string percent(const std::string& name, double share) {
    return name + " " + std::to_string(std::lround(share * 100.0)) + "%";
}

}  // namespace

std::vector<ShareSlice> stack_shares(const BalanceSpan& span, const BalanceSourceNamer& namer) {
    std::vector<ShareSlice> out;
    if (span.frames == 0 || span.sources.empty() || !namer) return out;
    const std::vector<spectral_match::Curve> share = spectral_match::shares(powers(span));
    std::vector<bool> drawn(share.size(), false);
    for (const std::size_t i : spectral_match::largest_sources(share, kChartSources)) {
        const BalanceSourceInfo info = namer(span.sources[i].kind, span.sources[i].strip_id);
        out.push_back({info.name, info.colour, share[i]});
        drawn[i] = true;
    }
    ShareSlice other{"Other", -1, {}};
    bool any = false;
    for (std::size_t i = 0; i < share.size(); ++i) {
        if (drawn[i]) continue;
        any = true;
        for (std::size_t p = 0; p < other.share.size(); ++p) other.share[p] += share[i][p];
    }
    if (any) out.push_back(other);
    return out;
}

RegionOwner name_region(const spectral_match::Region& region, const BalanceSpan& span,
                        const BalanceSourceNamer& namer) {
    RegionOwner owner;
    if (span.frames == 0 || span.sources.empty() || !namer) return owner;
    const spectral_match::Owners held = spectral_match::region_owners(region, powers(span));
    if (held.first < 0) return owner;
    const BalanceSpan::Source& a = span.sources[static_cast<std::size_t>(held.first)];
    const BalanceSourceInfo first = namer(a.kind, a.strip_id);
    owner.text = percent(first.name, held.first_share);
    owner.colour = first.colour;
    if (held.second >= 0) {
        const BalanceSpan::Source& b = span.sources[static_cast<std::size_t>(held.second)];
        owner.text += " + " + percent(namer(b.kind, b.strip_id).name, held.second_share);
    }
    return owner;
}

}  // namespace sonora::ui
