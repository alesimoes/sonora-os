// SPDX-License-Identifier: GPL-3.0-or-later
#include "band_corrector.h"

#include <cmath>

#include "narrow_law.h"

namespace sonora::native::stereo_lock {

namespace {
constexpr double kLn10Over20 = 0.11512925464970228;
// Closer than this to neutral, the smoothed correction snaps to exactly
// neutral, so an idle band returns to adding exactly zero (the bands' sum
// output) instead of approaching it forever.
constexpr double kSnapDb = 1e-4;
constexpr double kSnapK = 1e-6;
constexpr double kTinyPower = 1e-20;
// A target this close to the correction moves it at the release rate in
// either direction: the attack is for real changes, and following the
// estimator's own noise at the attack rate is what pumps (measured on
// steady noise: 0.11 dB peak-to-peak at 80 ms without it).
constexpr double kNearDb = 0.25;
constexpr double kNearK = 0.03;  // about 0.25 dB of side gain
}  // namespace

double soft_deadband(double d, double threshold) noexcept {
    if (!(threshold > 0.0)) return d;
    const double a = std::fabs(d);
    double u = (a - threshold) / threshold;
    if (!(u > 0.0)) return 0.0;
    if (u > 1.0) u = 1.0;
    const double y = a * u * u * (3.0 - 2.0 * u);
    return d < 0.0 ? -y : y;
}

void BandCorrector::reset() noexcept {
    c_db_ = 0.0;
    k_corr_ = 1.0;
    c_target_ = 0.0;
    k_target_ = 1.0;
    c_held_ = 0.0;
    k_held_db_ = 0.0;
    from_ = Gains{};
    to_ = Gains{};
    inv_frames_ = 1.0;
    idle_ = true;
}

double BandCorrector::balance_target(const BandTracker& in, const BandSettings& s) const noexcept {
    if (!s.balance) return 0.0;
    // Below the floor there is no reading: the last target holds.
    if (!in.active()) return c_target_;
    // Half the imbalance on each side, in opposite directions, so the dB
    // sum of the two gains is zero before the power renormalisation.
    double c = 0.5 * soft_deadband(in.balance_db(), s.threshold);
    const double m = s.max_db > 0.0 ? s.max_db : 0.0;
    if (!(c <= m)) c = c > 0.0 ? m : 0.0;  // NaN goes to 0
    if (c < -m) c = -m;
    return c;
}

Gains BandCorrector::balance_gains(const BandPowers& p) const noexcept {
    Gains g;
    if (c_db_ == 0.0) return g;  // exactly one: an idle band adds exactly zero
    // Positive c: the right is louder, so the left goes up and the right down.
    const double a = std::exp(c_db_ * kLn10Over20);
    const double b = 1.0 / a;
    // Power renormalisation (ADR-0383 step 2): P_L' + P_R' = P_L + P_R, so
    // the band keeps its weight in the mix.
    const double den = p.l * a * a + p.r * b * b;
    const double num = p.l + p.r;
    const double n = den > kTinyPower && num > kTinyPower ? std::sqrt(num / den) : 1.0;
    g.l = a * n;
    g.r = b * n;
    return g;
}

double BandCorrector::side_target(const BandPowers& p, const Gains& g, const BandSettings& s) const noexcept {
    if (!(s.amount > 0.0)) return 1.0;
    const double el = g.l * g.l * p.l, er = g.r * g.r * p.r, elr = g.l * g.r * p.lr;
    const double den = std::sqrt(el * er);
    if (!(den > kTinyPower)) return k_target_;  // no reading: hold
    const double rho = elr / den;
    if (!(rho < s.target)) return 1.0;
    const double em = 0.25 * (el + er + 2.0 * elr);
    const double es = 0.25 * (el + er - 2.0 * elr);
    if (!(es > kTinyPower)) return 1.0;
    // For a balanced pair rho = (E_M - E_S) / (E_M + E_S): the side energy
    // that gives the target is E_M (1 - t) / (1 + t).
    const double t = s.target;
    const double want = em > 0.0 ? em * (1.0 - t) / (1.0 + t) : 0.0;
    double k = std::sqrt(want / es);
    const double floor = 1.0 - (s.amount > 1.0 ? 1.0 : s.amount);
    if (!(k >= floor)) k = floor;
    return k > 1.0 ? 1.0 : k;
}

void BandCorrector::update(const BandTracker& in, const BandSettings& s, const Ballistics& b,
                           std::uint32_t frames) noexcept {
    c_target_ = balance_target(in, s);
    const bool c_grows = std::fabs(c_target_) > std::fabs(c_db_) && std::fabs(c_target_ - c_db_) > kNearDb;
    const double ca = c_grows ? b.attack : b.release;
    c_db_ += ca * (c_target_ - c_db_);
    if (c_target_ == 0.0 && std::fabs(c_db_) < kSnapDb) c_db_ = 0.0;

    const BandPowers& p = in.powers();
    const Gains g = balance_gains(p);
    k_target_ = side_target(p, g, s);
    const double ka = k_target_ < k_corr_ - kNearK ? b.attack : b.release;
    k_corr_ += ka * (k_target_ - k_corr_);
    if (k_target_ == 1.0 && 1.0 - k_corr_ < kSnapK) k_corr_ = 1.0;
    ramp_to(p, g, frames);
}

void BandCorrector::update_v2(const BandTracker& in, const BandSettings& s, const V2Settings& v, const Ballistics& b,
                              std::uint32_t frames) noexcept {
    // Below the floor there is no reading: the last target holds.
    if (!s.balance) c_target_ = 0.0;
    else if (in.active())
        c_target_ = clamp_db(0.5 * v.balance_depth * wide_deadband(in.balance_db(), s.threshold), s.max_db);
    c_held_ = hold_settled(c_held_, c_target_, c_db_);
    c_db_ = glide(c_db_, c_held_, b);

    const BandPowers& p = in.powers();
    const Gains g = balance_gains(p);
    BandSettings need = s;
    need.amount = 1.0;  // no floor: the depth and the range below bound it
    k_target_ = side_target(p, g, need);
    const double k_db = 20.0 * std::log10(k_corr_);
    k_held_db_ = hold_settled(k_held_db_, narrowing_db(k_target_, v.depth, v.range_db), k_db);
    const double next_db = glide(k_db, k_held_db_, b);
    k_corr_ = next_db >= 0.0 ? 1.0 : std::exp(next_db * kLn10Over20);
    ramp_to(p, g, frames);
}

void BandCorrector::ramp_to(const BandPowers& p, const Gains& g, std::uint32_t frames) noexcept {
    // The balance stage can raise the side energy of anti-correlated
    // material (its gains multiply P_LR by g_l g_r > 1); k takes that back,
    // so the band's side never ends wider than it came in.
    double cap = 1.0;
    if (g.l != 1.0 || g.r != 1.0) {
        const double es_in = 0.25 * (p.l + p.r - 2.0 * p.lr);
        const double es_1 = 0.25 * (g.l * g.l * p.l + g.r * g.r * p.r - 2.0 * g.l * g.r * p.lr);
        if (es_1 > es_in && es_1 > kTinyPower) cap = std::sqrt((es_in > 0.0 ? es_in : 0.0) / es_1);
    }

    from_ = to_;
    to_.l = g.l;
    to_.r = g.r;
    to_.k = cap < 1.0 ? k_corr_ * cap : k_corr_;
    inv_frames_ = 1.0 / static_cast<double>(frames == 0 ? 1 : frames);
    idle_ = from_.l == 1.0 && from_.r == 1.0 && from_.k == 1.0 && to_.l == 1.0 && to_.r == 1.0 && to_.k == 1.0;
}

}  // namespace sonora::native::stereo_lock
