// SPDX-License-Identifier: GPL-3.0-or-later
#include "synctracks/phase2/drum_roles.h"

#include <algorithm>
#include <cctype>
#include <cmath>

#include "synctracks/phase2/kit_names.h"
#include "synctracks/same_source.h"

namespace sonora::analyze::synctracks::phase2 {

namespace {

constexpr double kPi = 3.14159265358979323846;

// RBJ cookbook second-order sections (Bristow-Johnson, "Audio EQ Cookbook"),
// Q = 1/sqrt(2). Band shares only need the split, not a steep one.
std::vector<float> biquad(const std::vector<float>& x, double rate, double hz, bool high) {
    const double w = 2.0 * kPi * std::min(hz, 0.45 * rate) / rate, c = std::cos(w), a = std::sin(w) / (2.0 * std::sqrt(0.5));
    const double a0 = 1.0 + a;
    const double b0 = (high ? (1.0 + c) : (1.0 - c)) / 2.0 / a0, b1 = (high ? -(1.0 + c) : (1.0 - c)) / a0, b2 = b0;
    const double a1 = -2.0 * c / a0, a2 = (1.0 - a) / a0;
    std::vector<float> y(x.size());
    double x1 = 0, x2 = 0, y1 = 0, y2 = 0;
    for (std::size_t i = 0; i < x.size(); ++i) {
        const double v = b0 * x[i] + b1 * x1 + b2 * x2 - a1 * y1 - a2 * y2;
        x2 = x1, x1 = x[i], y2 = y1, y1 = std::fabs(v) < 1e-30 ? 0.0 : v;
        y[i] = float(y1);
    }
    return y;
}

double power(const std::vector<float>& x, double from, double to) {
    const std::int64_t n = std::int64_t(x.size());
    const std::int64_t a = std::max<std::int64_t>(0, std::int64_t(from)), b = std::min<std::int64_t>(n, std::int64_t(to));
    if (b <= a) return 0.0;
    double e = 0.0;
    for (std::int64_t i = a; i < b; ++i) e += double(x[std::size_t(i)]) * x[std::size_t(i)];
    return e / double(b - a);
}

std::string upper(const std::string& s) {
    std::string u;
    for (char c : s) u.push_back(char(std::toupper(static_cast<unsigned char>(c))));
    return u;
}

bool has_word(const std::string& u, const char* w) {
    const std::string word(w);
    for (std::size_t p = u.find(word); p != std::string::npos; p = u.find(word, p + 1)) {
        const bool left = p == 0 || !std::isalpha(static_cast<unsigned char>(u[p - 1]));
        const std::size_t e = p + word.size();
        const bool right = e >= u.size() || !std::isalpha(static_cast<unsigned char>(u[e]));
        if (left && right) return true;
    }
    return false;
}

}  // namespace

const char* drum_role_name(DrumRole r) {
    switch (r) {
    case DrumRole::kick: return "kick";
    case DrumRole::snare: return "snare";
    case DrumRole::tom: return "tom";
    case DrumRole::hat: return "hat";
    case DrumRole::overhead: return "overhead";
    case DrumRole::none: break;
    }
    return "none";
}

HitProfile hit_profile(const std::vector<float>& x, const std::vector<float>& lp100, const std::vector<float>& lp400,
                       const std::vector<float>& hp4k, double peak, double rate) {
    HitProfile p;
    const double a = peak, b = peak + 0.040 * rate;
    const double all = power(x, a, b), e100 = power(lp100, a, b), e400 = power(lp400, a, b), e4k = power(hp4k, a, b);
    if (all <= 0.0) return p;
    p.sub = std::min(1.0, e100 / all);
    p.low = std::max(0.0, std::min(1.0, e400 / all) - p.sub);
    p.high = std::min(1.0 - p.sub - p.low, e4k / all);
    p.mid = std::max(0.0, 1.0 - p.sub - p.low - p.high);
    // The quietest 20 ms of 150-350 ms after: wash (cymbals) never lets it
    // drop, while a dry drum does even when the next hit lands in the span.
    double floor_power = -1.0;
    for (int i = 0; i < 10; ++i) {
        const double a0 = peak + (0.150 + 0.020 * i) * rate;
        const double e = power(x, a0, a0 + 0.020 * rate);
        floor_power = floor_power < 0.0 ? e : std::min(floor_power, e);
    }
    p.decay = std::max(0.0, floor_power) / all;
    p.amp = std::sqrt(power(x, peak, peak + 0.020 * rate));
    return p;
}

// Validation D8: a sixteenth kick 100 ms before a rushed one had that one's
// ring across all of 150-350 ms and read as a held bass note. Reading every
// hit only up to its next onset was tried and withdrawn (30b92bad6), and in
// dense strokes it is noise: overlapping rings put the extrapolation anywhere
// from 0.001 to 2.4 on a 32nd-note kick run. So only a lone pair is re-read:
// no strong onset in the 250 ms before, exactly one in the 350 ms after.
double pair_decay(const std::vector<float>& x, const std::vector<Onset>& onsets, std::size_t j, const HitProfile& p,
                  double rate) {
    if (p.sub + p.low < 0.6 || p.decay < 0.2) return p.decay;
    const double peak = onsets[j].peak;
    double next = 0.0;
    int later = 0;
    for (std::size_t k = 0; k < onsets.size(); ++k) {
        if (k == j || onsets[k].strength < kStrongOnset) continue;
        if (k < j && onsets[k].peak > peak - 0.250 * rate) return p.decay;
        if (k > j && onsets[k].start <= peak + 0.350 * rate) {
            next = onsets[k].start;
            ++later;
        }
    }
    if (later != 1) return p.decay;
    // The last 20 ms before the next stroke, 5 ms clear of its rise and 50 ms
    // or more after this peak.
    const double end = next - 0.005 * rate, from = end - 0.020 * rate;
    if (from < peak + 0.050 * rate) return p.decay;
    const double all = power(x, peak, peak + 0.040 * rate);
    const double ratio = power(x, from, end) / all;
    if (ratio >= 1.0) return p.decay;
    // An exponential tail: the fall from the first 40 ms (centred at 20 ms) to
    // that window, carried to the span's last window (centred at 340 ms), so
    // classify_hit's threshold keeps its meaning. A kick of tau 0.18 s read at
    // 87 ms (0.49) lands at 0.03; a bass note of tau 0.8 s lands above 0.3.
    const double seen = (from + 0.010 * rate - (peak + 0.020 * rate)) / rate;
    return std::pow(ratio, (0.340 - 0.020) / seen);
}

// Thresholds from the band of the rise (5A.1): a kick's energy is under
// 100 Hz, a tom's fundamental 100-400 Hz, a hat's above 4 kHz and short,
// cymbal wash keeps ringing (decay), a snare is the broad rest.
DrumRole classify_hit(const HitProfile& p) {
    if (p.sub + p.low + p.mid + p.high <= 0.0) return DrumRole::none;
    // A low note that is still sounding 150-350 ms later is a bass or a
    // keyboard, not a drum: a kick or tom has fallen by over 7 dB by then.
    if (p.sub + p.low >= 0.6 && p.decay >= 0.2) return DrumRole::none;
    if (p.sub >= 0.45 || (p.sub + p.low >= 0.7 && p.sub >= p.low)) return DrumRole::kick;
    if (p.sub + p.low >= 0.6) return DrumRole::tom;
    if (p.high >= 0.6 && p.decay < 0.05) return DrumRole::hat;
    if (p.decay >= 0.05 && p.high >= 0.3) return DrumRole::overhead;
    if (p.mid + p.high >= 0.5) return DrumRole::snare;
    return DrumRole::none;
}

DrumRole role_from_name(const std::string& name) {
    const std::string u = upper(name);
    for (const char* w : {"KICK", "BMB", "BUMBO", "BD", "KIK", "BASSDRUM"})
        if (u.find(w) != std::string::npos && (has_word(u, w) || std::string(w).size() >= 4)) return DrumRole::kick;
    for (const char* w : {"SNARE", "CX", "CAIXA", "SN", "SD"})
        if (has_word(u, w) || (std::string(w).size() >= 4 && u.find(w) != std::string::npos)) return DrumRole::snare;
    for (const char* w : {"TOM", "T1", "T2", "T3", "T4", "SURDO", "FLOOR"})
        if (u.find(w) != std::string::npos) return DrumRole::tom;
    for (const char* w : {"OVER", "OH", "ROOM", "AMB"})
        if (has_word(u, w) || (std::string(w).size() >= 4 && u.find(w) != std::string::npos)) return DrumRole::overhead;
    for (const char* w : {"HAT", "HH", "CH", "CHIMBAL"})
        if (has_word(u, w) || u.find("HAT") != std::string::npos || u.find("CHIMBAL") != std::string::npos)
            return DrumRole::hat;
    return DrumRole::none;
}

bool track_role(const DrumTrackInput& in, const std::string& name, double rate, const std::atomic<bool>* cancel, TrackRole& role, TrackHits& hits) {
    role = TrackRole{};
    role.id = in.id;
    role.name = name;
    hits = TrackHits{};
    hits.id = in.id;
    hits.audio = &in.audio;
    const std::vector<std::vector<float>> members{in.audio};
    if (!detect_onsets(members, rate, cancel, hits.onsets)) return false;
    role.onsets = hits.onsets.size();
    const auto lp100 = biquad(in.audio, rate, 100.0, false), lp400 = biquad(in.audio, rate, 400.0, false);
    const auto hp4k = biquad(in.audio, rate, 4000.0, true);
    int votes[6] = {0, 0, 0, 0, 0, 0};
    int strong = 0, washed = 0;
    for (std::size_t j = 0; j < hits.onsets.size(); ++j) {
        const Onset& o = hits.onsets[j];
        HitProfile p = hit_profile(in.audio, lp100, lp400, hp4k, o.peak, rate);
        p.decay = pair_decay(in.audio, hits.onsets, j, p, rate);
        hits.profiles.push_back(p);
        hits.classes.push_back(classify_hit(p));
        if (o.strength < kStrongOnset) continue;
        ++strong;
        ++votes[int(hits.classes.back())];
        if (p.decay >= 0.05 && p.high >= 0.2) ++washed;
    }
    const DrumRole by_name = role_from_name(name);
    if (strong < 8) {  // too few hits to say anything from timbre
        role.role = DrumRole::none;
        return true;
    }
    int best = 1;
    for (int r = 2; r < 6; ++r)
        if (votes[r] > votes[best]) best = r;
    const int drum_votes = votes[1] + votes[2] + votes[3] + votes[4] + votes[5];
    role.role = DrumRole(best);
    role.role_confidence = double(votes[best]) / double(strong);
    // A mic hearing every drum with wash after the hits: the overheads.
    if (double(washed) >= 0.4 * strong) role.role = DrumRole::overhead;
    if (double(drum_votes) < 0.5 * strong) {  // mostly not drum hits: a drum only if the name says so and timbre allows
        role.role = DrumRole::none;
        role.role_confidence = 0.0;
        if (by_name != DrumRole::none && votes[int(by_name)] >= std::max(4, strong / 4)) {
            role.role = by_name;
            role.from_name = true;
        }
        return true;
    }
    if (role.role_confidence < 0.6 && by_name != DrumRole::none && votes[int(by_name)] > 0 && by_name != role.role) {
        role.role = by_name;
        role.from_name = true;
    }
    return true;
}

static std::vector<NameKind> kit_name_kinds(const std::vector<TrackRole>& roles, const Phase2Settings& settings) {
    std::vector<NameKind> kinds;
    for (const TrackRole& r : roles) {
        std::vector<std::string> groups;
        for (const auto& g : settings.track_groups)
            if (g.first == r.id) groups.push_back(g.second);
        kinds.push_back(track_kind(r.name, groups));
    }
    return kinds;
}

std::vector<std::uint64_t> kit_membership(std::vector<TrackRole>& roles, const std::vector<TrackHits>& hits,
                                          const Phase2Settings& settings, double max_lag_frames, bool& confirmed) {
    // Membership from the names and groups (kit_names.h): bleed makes a
    // keyboard's hits look like a snare's. Only a session where nothing is
    // named as a drum falls back to the timbre, other instruments still out.
    const std::vector<NameKind> kinds = kit_name_kinds(roles, settings);
    const bool by_metadata = std::find(kinds.begin(), kinds.end(), NameKind::drum) != kinds.end();
    auto may_join = [&](std::size_t i) { return by_metadata ? kinds[i] == NameKind::drum : kinds[i] != NameKind::other; };
    for (std::size_t i = 0; i < roles.size(); ++i)
        roles[i].proposed = by_metadata ? kinds[i] == NameKind::drum : roles[i].role != DrumRole::none && may_join(i);
    if (settings.link_same_source) {
        for (std::size_t i = 0; i < roles.size(); ++i) {
            if (roles[i].role == DrumRole::none || !roles[i].proposed) continue;
            for (std::size_t j = 0; j < roles.size(); ++j) {
                if (j == i || roles[j].linked_to != 0 || kinds[j] == NameKind::other) continue;
                // A drum track's duplicate or parallel copy is linked to the first drum it matches.
                if (roles[j].role != DrumRole::none && j < i) continue;
                double lag = 0.0;
                const double tight = source_tightness(hits[i].onsets, hits[j].onsets, settings.rate, max_lag_frames, lag);
                if (tight < 0.5) continue;
                // A same-source copy has the drum's own timbre; an overhead hears the kick too but is not a copy.
                if (roles[j].role != DrumRole::none && roles[j].role != roles[i].role) continue;
                roles[j].linked_to = roles[i].id;
                if (may_join(j)) roles[j].proposed = true;
            }
        }
    }
    confirmed = !settings.kit_ids.empty();
    std::vector<std::uint64_t> kit;
    for (auto& r : roles) {
        r.in_kit = confirmed ? std::find(settings.kit_ids.begin(), settings.kit_ids.end(), r.id) != settings.kit_ids.end()
                             : r.proposed;
        if (r.in_kit) kit.push_back(r.id);
        // Outside the kit a timbre role is noise in the report ("snare" on a
        // keyboard that bleeds): only kit tracks keep one.
        if (!r.proposed && !r.in_kit) {
            r.role = DrumRole::none;
            r.role_confidence = 0.0;
            r.from_name = false;
            r.linked_to = 0;
        }
    }
    // An operator-ticked id with no rendered track (a stale list) is kept so the caller sees it.
    if (confirmed)
        for (auto id : settings.kit_ids)
            if (std::find(kit.begin(), kit.end(), id) == kit.end()) kit.push_back(id);
    return kit;
}

}  // namespace sonora::analyze::synctracks::phase2
