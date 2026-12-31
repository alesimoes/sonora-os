// SPDX-License-Identifier: GPL-3.0-or-later
#include "loudness/balance_curves.h"

#include <algorithm>
#include <cmath>

namespace sonora::ui {

namespace {

// The history never needs more than the recent span at the engine's rate of
// messages, with room to spare.
constexpr std::size_t kMaxPast = 256;

// (b * nb - a * na) / (nb - na), never below zero by rounding.
spectral_match::Curve between(const spectral_match::Curve& a, double na,
                              const spectral_match::Curve& b, double nb) {
    spectral_match::Curve out{};
    for (std::size_t i = 0; i < out.size(); ++i) {
        out[i] = std::max(0.0, (b[i] * nb - a[i] * na) / (nb - na));
    }
    return out;
}

BalanceSpan span_of(const api::BalanceSpectra& s) {
    BalanceSpan span;
    span.frames = s.frames;
    span.master = s.master;
    for (const api::BalanceSource& src : s.sources) {
        span.sources.push_back({src.kind, src.strip_id, src.power});
    }
    return span;
}

bool same_sources(const api::BalanceSpectra& a, const api::BalanceSpectra& b) {
    if (a.sources.size() != b.sources.size()) return false;
    for (std::size_t i = 0; i < a.sources.size(); ++i) {
        if (a.sources[i].kind != b.sources[i].kind || a.sources[i].strip_id != b.sources[i].strip_id) {
            return false;
        }
    }
    return true;
}

}  // namespace

void BalanceHistory::push(const api::BalanceSpectra& spectra) {
    state_ = spectra.state;
    dropped_ = spectra.dropped_blocks;
    if (!past_.empty() && (past_.back().generation != spectra.generation ||
                           past_.back().frames > spectra.frames || !same_sources(past_.back(), spectra))) {
        past_.clear();
    }
    if (!past_.empty() && past_.back().frames == spectra.frames) {
        past_.back() = spectra;
        return;
    }
    past_.push_back(spectra);
    if (past_.size() > kMaxPast) past_.pop_front();
}

void BalanceHistory::clear() {
    past_.clear();
    state_ = api::BalanceState::Stopped;
    dropped_ = 0;
}

BalanceSpan BalanceHistory::average() const {
    return past_.empty() ? BalanceSpan{} : span_of(past_.back());
}

BalanceSpan BalanceHistory::recent(double sample_rate) const {
    if (past_.empty() || sample_rate <= 0.0) return average();
    const api::BalanceSpectra& now = past_.back();
    const auto wanted = static_cast<uint64_t>(
        std::ceil(kRecentSeconds * sample_rate / api::kBalanceHopFrames));
    const api::BalanceSpectra* from = nullptr;
    for (auto it = past_.rbegin(); it != past_.rend(); ++it) {
        if (now.frames >= wanted && it->frames <= now.frames - wanted) {
            from = &*it;
            break;
        }
    }
    if (from == nullptr) return span_of(now);
    const auto na = static_cast<double>(from->frames);
    const auto nb = static_cast<double>(now.frames);
    BalanceSpan span = span_of(now);
    span.frames = now.frames - from->frames;
    span.master = between(from->master, na, now.master, nb);
    for (std::size_t i = 0; i < span.sources.size(); ++i) {
        span.sources[i].power = between(from->sources[i].power, na, now.sources[i].power, nb);
    }
    return span;
}

BalanceComparison compare_balance(const BalanceSpan& mix,
                                  const std::vector<spectral_match::Curve>& references) {
    BalanceComparison c;
    c.has_mix = mix.frames > 0;
    c.has_reference = !references.empty();
    if (c.has_reference) c.reference_db = spectral_match::average_references(references);
    if (!c.has_mix) return c;
    const spectral_match::Curve db = spectral_match::curve_db(mix.master);
    if (c.has_reference) {
        c.difference = spectral_match::difference(db, c.reference_db);
        for (std::size_t i = 0; i < db.size(); ++i) c.mix_db[i] = c.reference_db[i] + c.difference.db[i];
    } else {
        const double level = spectral_match::match_level_db(db);
        for (std::size_t i = 0; i < db.size(); ++i) c.mix_db[i] = db[i] - level;
    }
    return c;
}

}  // namespace sonora::ui
