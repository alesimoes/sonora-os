// SPDX-License-Identifier: GPL-3.0-or-later
#include "mb_levels.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>

#include "mb_measure.h"
#include "mb_spectrogram.h"

namespace sonora::analyze::mixbalance {
namespace {

constexpr double kLowestHz = 30.0;     // under it a fader is not how the mix is fixed
constexpr double kHighestHz = 13000.0; // over it a lossy reference may hold nothing
constexpr double kBandFloorDb = 50.0;  // a band this far under the loudest is empty, not quiet
constexpr double kErrorUnitDb = 2.0;   // the band tolerance of MixTolerances
constexpr int kMaxIterations = 200;

std::size_t band_count(bool erb) { return erb ? std::size_t(kMaskingBands) : kMixBands; }

double band_hz(bool erb, std::size_t b) {
    return erb ? erb_band_centre_hz(int(b)) : std::sqrt(kMixBandEdgesHz[b] * kMixBandEdgesHz[b + 1]);
}

// Mean energy per band over the frames `use` marks.
std::vector<double> mean_bands(const Spectrogram& s, const std::vector<char>& use, bool erb) {
    const std::size_t bands = band_count(erb);
    const std::vector<float>& e = erb ? s.erb : s.band8;
    std::vector<double> mean(bands, 0.0);
    std::size_t n = 0;
    for (std::size_t t = 0; t < s.frames && t < use.size(); ++t) {
        if (!use[t]) continue;
        ++n;
        for (std::size_t b = 0; b < bands; ++b) mean[b] += double(e[t * bands + b]);
    }
    if (n > 0)
        for (double& m : mean) m /= double(n);
    return mean;
}

std::vector<char> loud_frames(const Spectrogram& s) {
    return gate_windows(std::vector<double>(s.total.begin(), s.total.end()));
}

std::vector<double> to_db(const std::vector<double>& energy) {
    std::vector<double> db;
    for (double e : energy) db.push_back(db10(e));
    return db;
}

double loudest(const std::vector<double>& db) { return *std::max_element(db.begin(), db.end()); }

struct Unit {
    std::vector<std::size_t> tracks;
    std::vector<double> energy;  // per band
};

std::vector<Unit> units_of(const Manifest& m, const std::vector<std::vector<double>>& energy, const std::string& leader) {
    std::vector<Unit> units;
    std::map<std::string, std::size_t> by_key;
    for (std::size_t i = 0; i < m.tracks.size() && i < energy.size(); ++i) {
        const ManifestTrack& t = m.tracks[i];
        double sum = 0.0;
        for (double e : energy[i]) sum += e;
        if (t.gain_db <= kTrackOffDb || !(sum > 0.0)) continue;
        const bool alone = t.id == leader || t.role.empty() || t.role == "other";
        const std::string key = alone ? "track/" + t.id : "role/" + t.role + "/" + t.bus;
        const auto [at, fresh] = by_key.emplace(key, units.size());
        if (fresh) units.push_back({{}, std::vector<double>(energy[i].size(), 0.0)});
        Unit& u = units[at->second];
        u.tracks.push_back(i);
        for (std::size_t b = 0; b < energy[i].size(); ++b) u.energy[b] += energy[i][b];
    }
    return units;
}

// The fit over the bands both sides can judge.
class Fit {
public:
    Fit(const std::vector<Unit>& units, const std::vector<double>& mix_db, const std::vector<double>& goal_db,
        const std::vector<std::size_t>& bands)
        : units_(units), bands_(bands) {
        for (std::size_t b : bands_) {
            offset_.push_back(mix_db[b] - goal_db[b]);
            double sum = 0.0;
            for (const Unit& u : units_) sum += u.energy[b];
            sum_.push_back(std::max(sum, 1e-30));
        }
    }

    // The error per band with moves `x`, its mean removed, and each unit's
    // share of the band's power (d error / d x before the mean is removed).
    void at(const std::vector<double>& x, std::vector<double>& error, std::vector<std::vector<double>>& share) const {
        const std::size_t n = bands_.size();
        error.assign(n, 0.0);
        share.assign(units_.size(), std::vector<double>(n, 0.0));
        double mean = 0.0;
        for (std::size_t k = 0; k < n; ++k) {
            double total = 0.0;
            for (std::size_t u = 0; u < units_.size(); ++u) {
                share[u][k] = std::pow(10.0, x[u] / 10.0) * units_[u].energy[bands_[k]];
                total += share[u][k];
            }
            total = std::max(total, 1e-30);
            for (auto& s : share) s[k] /= total;
            error[k] = offset_[k] + db10(total) - db10(sum_[k]);
            mean += error[k] / double(n);
        }
        for (double& e : error) e -= mean;
    }

    double cost(const std::vector<double>& x) const {
        const double rms = rms_error(x);
        double move = 0.0;
        for (double v : x) move += v * v;
        return rms * rms / (kErrorUnitDb * kErrorUnitDb) + kLevelRidge * move / double(x.size());
    }

    double rms_error(const std::vector<double>& x) const {
        std::vector<double> e;
        std::vector<std::vector<double>> share;
        at(x, e, share);
        double sq = 0.0;
        for (double v : e) sq += v * v;
        return std::sqrt(sq / double(e.size()));
    }

    std::vector<double> solve(double limit) const;

private:
    const std::vector<Unit>& units_;
    const std::vector<std::size_t>& bands_;
    std::vector<double> offset_, sum_;
};

// a x = b by elimination with partial pivoting; `a` is symmetric positive
// definite here (the ridge and the damping are on its diagonal).
std::vector<double> solve_linear(std::vector<std::vector<double>> a, std::vector<double> b) {
    const std::size_t n = b.size();
    for (std::size_t c = 0; c < n; ++c) {
        std::size_t p = c;
        for (std::size_t r = c + 1; r < n; ++r)
            if (std::fabs(a[r][c]) > std::fabs(a[p][c])) p = r;
        std::swap(a[c], a[p]);
        std::swap(b[c], b[p]);
        if (std::fabs(a[c][c]) < 1e-15) continue;
        for (std::size_t r = c + 1; r < n; ++r) {
            const double f = a[r][c] / a[c][c];
            for (std::size_t k = c; k < n; ++k) a[r][k] -= f * a[c][k];
            b[r] -= f * b[c];
        }
    }
    std::vector<double> x(n, 0.0);
    for (std::size_t i = n; i-- > 0;) {
        double s = b[i];
        for (std::size_t k = i + 1; k < n; ++k) s -= a[i][k] * x[k];
        x[i] = std::fabs(a[i][i]) < 1e-15 ? 0.0 : s / a[i][i];
    }
    return x;
}

std::vector<double> Fit::solve(double limit) const {
    const std::size_t n = units_.size(), bands = bands_.size();
    const double w = 1.0 / (double(bands) * kErrorUnitDb * kErrorUnitDb), ridge = kLevelRidge / double(n);
    std::vector<double> x(n, 0.0);
    double damping = 1e-3, best = cost(x);
    for (int i = 0; i < kMaxIterations && damping < 1e4; ++i) {
        std::vector<double> e;
        std::vector<std::vector<double>> j;
        at(x, e, j);
        for (auto& row : j) {
            double mean = 0.0;
            for (double v : row) mean += v / double(bands);
            for (double& v : row) v -= mean;
        }
        // A move held at the limit stays out of the step while the slope still pushes it there.
        std::vector<std::vector<double>> a(n, std::vector<double>(n, 0.0));
        std::vector<double> g(n, 0.0);
        for (std::size_t u = 0; u < n; ++u) {
            for (std::size_t k = 0; k < bands; ++k) g[u] += w * j[u][k] * e[k];
            g[u] += ridge * x[u];
        }
        auto held = [&](std::size_t u) { return (x[u] >= limit && g[u] < 0.0) || (x[u] <= -limit && g[u] > 0.0); };
        std::vector<double> rhs(n, 0.0);
        for (std::size_t u = 0; u < n; ++u) {
            a[u][u] = ridge + damping;
            if (held(u)) continue;
            rhs[u] = -g[u];
            for (std::size_t v = 0; v < n; ++v)
                if (!held(v))
                    for (std::size_t k = 0; k < bands; ++k) a[u][v] += w * j[u][k] * j[v][k];
        }
        const std::vector<double> step = solve_linear(a, rhs);
        std::vector<double> y(n);
        for (std::size_t u = 0; u < n; ++u) y[u] = std::min(limit, std::max(-limit, x[u] + step[u]));
        const double c = cost(y);
        if (c < best - 1e-10) {
            best = c;
            x = y;
            damping = std::max(damping / 3.0, 1e-6);
        } else {
            damping *= 4.0;
        }
    }
    return x;
}

std::string hz_text(double hz) {
    char b[32];
    if (hz >= 1000.0) std::snprintf(b, sizeof b, "%.1f kHz", hz / 1000.0);
    else std::snprintf(b, sizeof b, "%.0f Hz", hz);
    return b;
}

// Where the unit is heard and the mix is off in the direction the move corrects.
std::string reason_for(const std::vector<double>& error, const std::vector<double>& share,
                       const std::vector<std::size_t>& bands, double move, const LevelGoal& goal) {
    double worst = 0.0;
    std::size_t at = bands.front();
    for (std::size_t k = 0; k < bands.size(); ++k) {
        const double v = (move < 0.0 ? error[k] : -error[k]) * share[k];
        if (v > worst) {
            worst = v;
            at = bands[k];
        }
    }
    const std::string how = move < 0.0 ? "too loud" : "too quiet";
    return how + (worst > 0.0 ? " around " + hz_text(band_hz(goal.erb, at)) : std::string()) + " against " + goal.against;
}

}  // namespace

bool level_goal_of_reference(const MonoBuffer& reference, LevelGoal& out, std::string& error) {
    Spectrogram s;
    if (!compute_spectrogram(reference.samples, reference.sample_rate, s)) {
        error = "mixbalance: the reference cannot be analysed at this sample rate";
        return false;
    }
    out = LevelGoal{};
    out.erb = true;
    out.band_db = to_db(mean_bands(s, loud_frames(s), true));
    out.against = "the reference";
    return true;
}

LevelGoal level_goal_of_curve(const MixTarget& target) {
    LevelGoal g;
    g.band_db.assign(target.curve.spectrum_db.begin(), target.curve.spectrum_db.end());
    g.max_move_db = target.provisional ? kLevelMaxProvisionalDb : kLevelMaxDb;
    g.against = std::string("the ") + mix_genre_name(target.curve.genre) + " curve" +
                (target.provisional ? " (provisional)" : "");
    return g;
}

std::vector<LevelMove> propose_levels(const Manifest& manifest, const std::vector<MixTrackInput>& tracks,
                                      const std::string& leader, const LevelGoal& goal) {
    if (tracks.empty() || tracks.size() != manifest.tracks.size() || goal.band_db.size() != band_count(goal.erb)) return {};
    std::vector<float> sum(tracks.front().audio.samples.size(), 0.0f);
    for (const auto& t : tracks)
        for (std::size_t i = 0; i < sum.size() && i < t.audio.samples.size(); ++i) sum[i] += t.audio.samples[i];
    Spectrogram mix;
    if (!compute_spectrogram(sum, tracks.front().audio.sample_rate, mix)) return {};
    const std::vector<char> use = loud_frames(mix);
    const std::vector<double> mix_db = to_db(mean_bands(mix, use, goal.erb));

    std::vector<std::vector<double>> energy;
    for (const auto& t : tracks) {
        Spectrogram s;
        // A track that cannot be measured has no energy: it is not in any unit.
        energy.push_back(compute_spectrogram(t.audio.samples, t.audio.sample_rate, s)
                             ? mean_bands(s, use, goal.erb)
                             : std::vector<double>(band_count(goal.erb), 0.0));
    }
    const std::vector<Unit> units = units_of(manifest, energy, leader);
    if (units.size() < 2) return {};  // one thing alone has no balance

    std::vector<std::size_t> bands;
    const double mix_floor = loudest(mix_db) - kBandFloorDb, goal_floor = loudest(goal.band_db) - kBandFloorDb;
    for (std::size_t b = 0; b < mix_db.size(); ++b) {
        const double hz = band_hz(goal.erb, b);
        if (hz >= kLowestHz && hz <= kHighestHz && mix_db[b] > mix_floor && goal.band_db[b] > goal_floor) bands.push_back(b);
    }
    if (bands.size() < 3) return {};

    const Fit fit(units, mix_db, goal.band_db, bands);
    std::vector<double> x = fit.solve(goal.max_move_db);
    for (double& v : x) {
        v = std::round(v / kLevelStepDb) * kLevelStepDb;
        if (std::fabs(v) < kLevelMinMoveDb) v = 0.0;
    }
    const std::vector<double> still(units.size(), 0.0);
    if (fit.rms_error(x) > fit.rms_error(still) - kLevelMinGainDb) return {};

    std::vector<double> error;
    std::vector<std::vector<double>> share;
    fit.at(still, error, share);
    std::vector<LevelMove> out;
    for (std::size_t u = 0; u < units.size(); ++u) {
        if (x[u] == 0.0) continue;
        const std::string why = reason_for(error, share[u], bands, x[u], goal);
        for (std::size_t i : units[u].tracks) out.push_back({manifest.tracks[i].id, x[u], why});
    }
    return out;
}

void apply_levels(const std::vector<LevelMove>& levels, std::vector<MixTrackInput>& tracks) {
    for (const LevelMove& m : levels)
        for (MixTrackInput& t : tracks)
            if (t.track_id == m.track_id) {
                const float g = static_cast<float>(std::pow(10.0, m.gain_db / 20.0));
                for (float& s : t.audio.samples) s *= g;
            }
}

}  // namespace sonora::analyze::mixbalance
