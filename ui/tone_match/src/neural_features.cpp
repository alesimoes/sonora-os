// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/ui_tone_match/neural_features.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>

namespace sonora::ui_tone_match {

namespace {

// Spec 2.3. A negative gate means the feature is not gated at that tier.
struct GateRow {
    const char* token;  // found in the analyzer's feature name, lower-cased
    const char* label;
    double exact, matched, approx;
};

// Order matters: "odd_even" must be found before "harmonics".
constexpr GateRow kGates[] = {
    {"esr", "ESR, held-out 20 %", 0.02, -1, -1},
    {"odd", "Odd / even ratio", -1, 1.5, 2.0},
    {"slope", "Level slope", -1, 1.5, 2.0},
    {"harmonic", "Harmonics H2 to H7", 1.0, 2.0, 3.0},
    {"spectrum", "Spectrum", 0.5, 1.0, 1.5},
    {"mfcc", "Timbre (MFCC)", -1, 1.5, 2.0},
    {"timbre", "Timbre (MFCC)", -1, 1.5, 2.0},
    {"crest", "Envelope crest", 0.5, 1.0, 1.5},
    {"decay", "Decay 10 to 90 %", -1, 15.0, 20.0},
    {"fizz", "Fizz, 5 to 12 kHz", -1, 1.5, 2.0},
    {"onset", "Onset to sustain", -1, -1, 1.5},
    {"flatness", "Flatness above 5 kHz", -1, -1, 0.05},
};

std::string lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

const GateRow* find_gate(const std::string& name) {
    const std::string n = lower(name);
    for (const auto& g : kGates)
        if (n.find(g.token) != std::string::npos) return &g;
    return nullptr;
}

double gate_for(const GateRow& g, TierKind t) {
    switch (t) {
    case TierKind::Exact: return g.exact;
    case TierKind::Matched: return g.matched;
    case TierKind::Approximate: return g.approx;
    case TierKind::NotReached: break;
    }
    return -1;
}

std::string humanise(const std::string& name) {
    std::string s = name;
    for (char& c : s)
        if (c == '_') c = ' ';
    if (!s.empty()) s[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(s[0])));
    return s;
}

std::string num(double v, int decimals) {
    char b[48];
    std::snprintf(b, sizeof b, "%.*f", decimals, v);
    return b;
}

std::string unit_text(const std::string& u) { return (u.empty() || u == "ratio") ? std::string() : " " + u; }

// The tier a feature reached: the highest from the mode's ceiling down whose
// gate the residual meets. The analyzer's gate is for the ceiling; a lower
// tier's gate is scaled by it, so a unit the report writes differently from
// the table (a fraction for a percent) still compares like with like.
TierKind reached_tier(const analyze::FeatureRow& f, const GateRow* g, TierKind ceiling) {
    const bool passed = f.passed && std::isfinite(f.residual) && f.residual <= f.gate + 1e-6f;
    if (passed) return ceiling;
    if (g == nullptr || !std::isfinite(f.residual)) return TierKind::NotReached;
    const double at_ceiling = gate_for(*g, ceiling);
    if (at_ceiling <= 0.0 || f.gate <= 0.0f) return TierKind::NotReached;
    const double scale = f.gate / at_ceiling;
    for (int t = static_cast<int>(ceiling) + 1; t < static_cast<int>(TierKind::NotReached); ++t) {
        const double lower_gate = gate_for(*g, static_cast<TierKind>(t));
        if (lower_gate > 0.0 && f.residual <= lower_gate * scale + 1e-9) return static_cast<TierKind>(t);
    }
    return TierKind::NotReached;
}

Tone chip_for(TierKind reached, TierKind ceiling) {
    if (reached == ceiling) return Tone::Within;
    return reached == TierKind::NotReached ? Tone::Beyond : Tone::Close;
}

std::string reason_for(const analyze::FeatureRow& f, const std::string& label, TierKind ceiling) {
    if (!f.reason.empty()) return f.reason;
    const int d = f.gate < 0.1f ? 3 : 1;
    return label + ": residual " + num(f.residual, d) + unit_text(f.unit) + ", gate " + num(f.gate, d) +
           unit_text(f.unit) + " for " + tier_word(ceiling);
}

}  // namespace

TierKind tier_of(sonora::tonematch::Tier t) noexcept {
    switch (t) {
    case sonora::tonematch::Tier::Exact: return TierKind::Exact;
    case sonora::tonematch::Tier::Matched: return TierKind::Matched;
    case sonora::tonematch::Tier::Approximate: return TierKind::Approximate;
    case sonora::tonematch::Tier::NotReached: break;
    }
    return TierKind::NotReached;
}

TierKind ceiling_of(NeuralMode m) noexcept {
    switch (m) {
    case NeuralMode::Capture: return TierKind::Exact;
    case NeuralMode::Isolated: return TierKind::Matched;
    case NeuralMode::Mix: break;
    }
    return TierKind::Approximate;
}

NeuralMode mode_of(sonora::tonematch::Mode m) noexcept {
    switch (m) {
    case sonora::tonematch::Mode::Capture: return NeuralMode::Capture;
    case sonora::tonematch::Mode::Isolated: return NeuralMode::Isolated;
    case sonora::tonematch::Mode::Mix: break;
    }
    return NeuralMode::Mix;
}

sonora::tonematch::Mode contract_mode(NeuralMode m) noexcept {
    switch (m) {
    case NeuralMode::Capture: return sonora::tonematch::Mode::Capture;
    case NeuralMode::Isolated: return sonora::tonematch::Mode::Isolated;
    case NeuralMode::Mix: break;
    }
    return sonora::tonematch::Mode::Mix;
}

std::string tier_word(TierKind t) {
    switch (t) {
    case TierKind::Exact: return "Exact capture";
    case TierKind::Matched: return "Matched";
    case TierKind::Approximate: return "Approximate";
    case TierKind::NotReached: break;
    }
    return "Not reached";
}

BadgeView make_badge(TierKind t) {
    BadgeView b;
    b.tier = t;
    switch (t) {
    case TierKind::Exact: b.key = "exact"; b.text = "EXACT CAPTURE"; break;
    case TierKind::Matched: b.key = "matched"; b.text = "MATCHED"; break;
    case TierKind::Approximate: b.key = "approximate"; b.text = "APPROXIMATE"; break;
    case TierKind::NotReached: b.key = "not_reached"; b.text = "NOT REACHED"; break;
    }
    return b;
}

Judged judge_features(const analyze::TonematchNeuralReport& report) {
    Judged out;
    const TierKind ceiling = ceiling_of(mode_of(report.mode));
    // Larger is lower: the badge is the worst of the ceiling, the analyzer's
    // own tier and every row.
    TierKind badge = std::max(ceiling, tier_of(report.tier));
    for (const analyze::FeatureRow& f : report.features) {
        const GateRow* g = find_gate(f.name);
        const std::string label = g != nullptr ? g->label : humanise(f.name);
        const TierKind reached = reached_tier(f, g, ceiling);
        FeatureRowView row;
        row.name = label;
        const int d = f.gate < 0.1f ? 3 : 1;
        const std::string u = unit_text(f.unit);
        row.residual = "Residual " + num(f.residual, d) + u + " / gate " + num(f.gate, d) + u;
        row.tone = chip_for(reached, ceiling);
        row.chip = row.tone == Tone::Within ? "WITHIN" : (row.tone == Tone::Close ? "CLOSE" : "BEYOND");
        if (row.tone != Tone::Within) row.reason = reason_for(f, label, ceiling);
        if (reached == TierKind::NotReached) ++out.below_approximate;
        badge = std::max(badge, reached);
        out.rows.push_back(std::move(row));
    }
    out.badge = badge;
    return out;
}

}  // namespace sonora::ui_tone_match
