// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/tonaltrim/sliced_fft.h"

#include <cmath>
#include <utility>

namespace sonora::tonaltrim {

bool SlicedFft::prepare(std::uint32_t m) {
    if (m < 2 || (m & (m - 1)) != 0) return false;
    m_ = m;
    log2m_ = 0;
    while ((1u << log2m_) < m) ++log2m_;
    rev_.assign(m, 0);
    for (std::uint32_t i = 0; i < m; ++i) {
        std::uint32_t r = 0;
        for (std::uint32_t b = 0; b < log2m_; ++b)
            if ((i >> b) & 1u) r |= 1u << (log2m_ - 1 - b);
        rev_[i] = r;
    }
    const double pi = 3.14159265358979323846;
    tw_.assign(m / 2 + 1, {});
    for (std::uint32_t k = 0; k <= m / 2; ++k) tw_[k] = std::polar(1.0, -2.0 * pi * k / m);
    begin();
    return true;
}

void SlicedFft::begin() noexcept SONORA_RT {
    reversed_ = false;
    i_ = 0;
    stage_ = 1;
    b_ = 0;
}

bool SlicedFft::step(std::complex<double>* d, std::uint32_t budget) noexcept SONORA_RT {
    if (!reversed_) {
        while (i_ < m_ && budget > 0) {
            const std::uint32_t r = rev_[i_];
            if (i_ < r) std::swap(d[i_], d[r]);
            ++i_;
            --budget;
        }
        if (i_ < m_) return false;
        reversed_ = true;
    }
    const std::uint32_t total = m_ / 2;
    while (stage_ <= log2m_) {
        const std::uint32_t half = 1u << (stage_ - 1);
        const std::uint32_t stride = m_ >> stage_;
        while (b_ < total && budget > 0) {
            const std::uint32_t j = b_ & (half - 1);
            const std::uint32_t a = ((b_ >> (stage_ - 1)) << stage_) + j;
            const std::complex<double> w = tw_[static_cast<std::size_t>(j) * stride];
            const double xr = d[a + half].real(), xi = d[a + half].imag();
            // Spelled out: std::complex's operator* is the slow NaN-recovering one.
            const double vr = xr * w.real() - xi * w.imag(), vi = xr * w.imag() + xi * w.real();
            const double ur = d[a].real(), ui = d[a].imag();
            d[a] = {ur + vr, ui + vi};
            d[a + half] = {ur - vr, ui - vi};
            ++b_;
            --budget;
        }
        if (b_ < total) return false;
        b_ = 0;
        ++stage_;
    }
    return true;
}

}  // namespace sonora::tonaltrim
