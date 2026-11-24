// SPDX-License-Identifier: GPL-3.0-or-later
#include "cma_es.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>

namespace sonora::analyze::tonematch {
namespace {

double mean_of(const std::vector<double>& v) {
    if (v.empty()) return 0.3;
    double s = 0.0;
    for (double x : v) s += x;
    return s / double(v.size());
}

}  // namespace

CmaEs::CmaEs(std::vector<double> mean, double sigma, int population, std::uint64_t seed)
    : n_(static_cast<int>(mean.size())),
      lambda_(std::max(population, 4)),
      mu_(std::max(population, 4) / 2),
      mean_(std::move(mean)),
      sigma_(sigma),
      rng_(seed) {
    const double n = double(std::max(n_, 1));
    w_.resize(std::size_t(mu_));
    double sum = 0.0, sum2 = 0.0;
    for (int i = 0; i < mu_; ++i) {
        w_[std::size_t(i)] = std::log(double(mu_) + 0.5) - std::log(double(i) + 1.0);
        sum += w_[std::size_t(i)];
    }
    for (double& w : w_) w /= sum;
    for (double w : w_) sum2 += w * w;
    mueff_ = 1.0 / sum2;
    cc_ = (4.0 + mueff_ / n) / (n + 4.0 + 2.0 * mueff_ / n);
    cs_ = (mueff_ + 2.0) / (n + mueff_ + 5.0);
    c1_ = 2.0 / ((n + 1.3) * (n + 1.3) + mueff_);
    cmu_ = std::min(1.0 - c1_, 2.0 * (mueff_ - 2.0 + 1.0 / mueff_) / ((n + 2.0) * (n + 2.0) + mueff_));
    damps_ = 1.0 + 2.0 * std::max(0.0, std::sqrt((mueff_ - 1.0) / (n + 1.0)) - 1.0) + cs_;
    chi_n_ = std::sqrt(n) * (1.0 - 1.0 / (4.0 * n) + 1.0 / (21.0 * n * n));
    pc_.assign(std::size_t(n_), 0.0);
    ps_.assign(std::size_t(n_), 0.0);
    d_.assign(std::size_t(n_), 1.0);
    c_.assign(std::size_t(n_), std::vector<double>(std::size_t(n_), 0.0));
    b_ = c_;
    for (int i = 0; i < n_; ++i) c_[std::size_t(i)][std::size_t(i)] = b_[std::size_t(i)][std::size_t(i)] = 1.0;
}

CmaEs::CmaEs(std::vector<double> mean, const std::vector<double>& sigmas, int population, std::uint64_t seed)
    : CmaEs(std::move(mean), mean_of(sigmas), population, seed) {
    if (sigmas.size() != std::size_t(n_)) return;
    // C = diag((s / sigma)^2), B = I, D = s / sigma: the same decomposition
    // eigen() would reach, so the first generation samples N(mean, diag(s^2)).
    for (std::size_t i = 0; i < sigmas.size(); ++i) {
        d_[i] = sigmas[i] / sigma_;
        c_[i][i] = d_[i] * d_[i];
    }
}

// Box-Muller from two uniforms built from the generator's raw 64-bit words.
double CmaEs::normal() {
    const double two53 = 9007199254740992.0;
    const double u1 = (double(rng_() >> 11) + 1.0) / (two53 + 1.0);  // (0, 1)
    const double u2 = double(rng_() >> 11) / two53;
    return std::sqrt(-2.0 * std::log(u1)) * std::cos(6.283185307179586 * u2);
}

std::vector<std::vector<double>> CmaEs::ask() {
    pop_.assign(std::size_t(lambda_), std::vector<double>(std::size_t(n_), 0.0));
    for (auto& x : pop_) {
        std::vector<double> z(static_cast<std::size_t>(n_), 0.0);
        for (double& v : z) v = normal();
        for (int k = 0; k < n_; ++k) {
            double y = 0.0;
            for (int i = 0; i < n_; ++i) y += b_[std::size_t(k)][std::size_t(i)] * d_[std::size_t(i)] * z[std::size_t(i)];
            x[std::size_t(k)] = std::min(1.0, std::max(0.0, mean_[std::size_t(k)] + sigma_ * y));
        }
    }
    return pop_;
}

void CmaEs::tell(const std::vector<double>& costs) {
    if (n_ == 0 || costs.size() != pop_.size()) return;
    std::vector<std::size_t> order(pop_.size());
    std::iota(order.begin(), order.end(), std::size_t(0));
    auto key = [&](std::size_t i) { return std::isfinite(costs[i]) ? costs[i] : std::numeric_limits<double>::infinity(); };
    std::stable_sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) { return key(a) < key(b); });

    const std::size_t n = std::size_t(n_);
    std::vector<std::vector<double>> y(static_cast<std::size_t>(mu_), std::vector<double>(n, 0.0));
    std::vector<double> ymean(n, 0.0);
    for (int i = 0; i < mu_; ++i)
        for (std::size_t k = 0; k < n; ++k) {
            y[std::size_t(i)][k] = (pop_[order[std::size_t(i)]][k] - mean_[k]) / sigma_;
            ymean[k] += w_[std::size_t(i)] * y[std::size_t(i)][k];
        }
    for (std::size_t k = 0; k < n; ++k) mean_[k] += sigma_ * ymean[k];

    // C^(-1/2) ymean = B D^-1 B^T ymean
    std::vector<double> t(n, 0.0), inv(n, 0.0);
    for (std::size_t i = 0; i < n; ++i) {
        for (std::size_t k = 0; k < n; ++k) t[i] += b_[k][i] * ymean[k];
        t[i] /= d_[i];
    }
    for (std::size_t k = 0; k < n; ++k)
        for (std::size_t i = 0; i < n; ++i) inv[k] += b_[k][i] * t[i];
    double ps_norm = 0.0;
    for (std::size_t k = 0; k < n; ++k) {
        ps_[k] = (1.0 - cs_) * ps_[k] + std::sqrt(cs_ * (2.0 - cs_) * mueff_) * inv[k];
        ps_norm += ps_[k] * ps_[k];
    }
    ps_norm = std::sqrt(ps_norm);
    const double hsig =
        ps_norm / std::sqrt(1.0 - std::pow(1.0 - cs_, 2.0 * double(generation_ + 1))) / chi_n_ < 1.4 + 2.0 / (double(n_) + 1.0)
            ? 1.0
            : 0.0;
    for (std::size_t k = 0; k < n; ++k) pc_[k] = (1.0 - cc_) * pc_[k] + hsig * std::sqrt(cc_ * (2.0 - cc_) * mueff_) * ymean[k];
    for (std::size_t r = 0; r < n; ++r)
        for (std::size_t c = 0; c < n; ++c) {
            double rank_mu = 0.0;
            for (int i = 0; i < mu_; ++i) rank_mu += w_[std::size_t(i)] * y[std::size_t(i)][r] * y[std::size_t(i)][c];
            c_[r][c] = (1.0 - c1_ - cmu_) * c_[r][c] +
                       c1_ * (pc_[r] * pc_[c] + (1.0 - hsig) * cc_ * (2.0 - cc_) * c_[r][c]) + cmu_ * rank_mu;
        }
    sigma_ *= std::exp(cs_ / damps_ * (ps_norm / chi_n_ - 1.0));
    sigma_ = std::min(1.0, std::max(1e-8, sigma_));
    ++generation_;
    eigen();
}

// Jacobi eigenvalue iteration on the symmetric C; columns of b_ are the
// eigenvectors, d_ the square roots of the eigenvalues (floored: a covariance
// that has lost rank must not divide by zero).
void CmaEs::eigen() {
    const std::size_t n = std::size_t(n_);
    auto a = c_;
    for (std::size_t r = 0; r < n; ++r)
        for (std::size_t c = r + 1; c < n; ++c) a[r][c] = a[c][r] = 0.5 * (a[r][c] + a[c][r]);
    auto v = std::vector<std::vector<double>>(n, std::vector<double>(n, 0.0));
    for (std::size_t i = 0; i < n; ++i) v[i][i] = 1.0;
    for (int sweep = 0; sweep < 60; ++sweep) {
        double off = 0.0;
        for (std::size_t p = 0; p < n; ++p)
            for (std::size_t q = p + 1; q < n; ++q) off += a[p][q] * a[p][q];
        if (off < 1e-24) break;
        for (std::size_t p = 0; p < n; ++p)
            for (std::size_t q = p + 1; q < n; ++q) {
                if (std::fabs(a[p][q]) < 1e-300) continue;
                const double theta = (a[q][q] - a[p][p]) / (2.0 * a[p][q]);
                const double t = (theta >= 0.0 ? 1.0 : -1.0) / (std::fabs(theta) + std::sqrt(theta * theta + 1.0));
                const double c = 1.0 / std::sqrt(t * t + 1.0), s = t * c;
                for (std::size_t k = 0; k < n; ++k) {
                    const double akp = a[k][p], akq = a[k][q];
                    a[k][p] = c * akp - s * akq;
                    a[k][q] = s * akp + c * akq;
                }
                for (std::size_t k = 0; k < n; ++k) {
                    const double apk = a[p][k], aqk = a[q][k];
                    a[p][k] = c * apk - s * aqk;
                    a[q][k] = s * apk + c * aqk;
                }
                for (std::size_t k = 0; k < n; ++k) {
                    const double vkp = v[k][p], vkq = v[k][q];
                    v[k][p] = c * vkp - s * vkq;
                    v[k][q] = s * vkp + c * vkq;
                }
            }
    }
    for (std::size_t i = 0; i < n; ++i) d_[i] = std::sqrt(std::max(a[i][i], 1e-20));
    b_ = v;
}

double CmaEs::step_extent() const {
    double m = 0.0;
    for (double d : d_) m = std::max(m, d);
    return sigma_ * m;
}

}  // namespace sonora::analyze::tonematch
