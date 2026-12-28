// SPDX-License-Identifier: GPL-3.0-or-later
//
// Stage 11's floor (plan native-mastering-v2 section 7, row 21): however far
// the width is turned up, the correlation of each band stays at 0.2 or more
// and the mono fold loses less than 3 dB; the lows are never widened; and
// where the floor has nothing to do the stage is AS Imager, sample for sample.
#include "low_signals.h"
#include "safe_imager.h"
#include "sonora/native/imager.h"

using namespace m2_test;
using namespace sonora::native;
namespace m2 = sonora::native::mastering2;

namespace {

// Noise with a side of `side` times its mid, in every band.
Chans pair(double side, std::size_t n) {
    const Chans a = noise(n, 0.2, 5u, 1), b = noise(n, 0.2, 99u, 1);
    Chans x = zeros(n);
    for (std::size_t i = 0; i < n; ++i) {
        x[0][i] = static_cast<float>(a[0][i] + side * b[0][i]);
        x[1][i] = static_cast<float>(a[0][i] - side * b[0][i]);
    }
    return x;
}

struct Image {
    double correlation, mono_loss_db, side_over_mid;
};

Image image_of(const Chans& y, double lo, double hi) {
    const std::vector<double> l = band(y[0], lo, hi), r = band(y[1], lo, hi);
    double lr = 0.0, ll = 0.0, rr = 0.0, mm = 0.0, ss = 0.0;
    for (std::size_t i = y[0].size() / 2; i < y[0].size(); ++i) {  // settled
        lr += l[i] * r[i];
        ll += l[i] * l[i];
        rr += r[i] * r[i];
        mm += 0.25 * (l[i] + r[i]) * (l[i] + r[i]);
        ss += 0.25 * (l[i] - r[i]) * (l[i] - r[i]);
    }
    return {lr / std::sqrt(ll * rr), 10.0 * std::log10((mm + ss) / mm), std::sqrt(ss / mm)};
}

Chans through(std::unique_ptr<Processor> p, const Chans& x, float low, float mid, float high) {
    p->set_param(imager::kWidthLow, low);
    p->set_param(imager::kWidthMid, mid);
    p->set_param(imager::kWidthHigh, high);
    CHECK(p->prepare(kFs, 128, 2));
    return render(*p, x);
}

const double kBandHz[3][2] = {{30.0, 110.0}, {250.0, 3000.0}, {5500.0, 16000.0}};

void widening_stops_at_the_floor() {
    for (const double side : {0.3, 0.5, 0.7}) {
        const Chans x = pair(side, 48000 * 4);
        const Chans y = through(m2::make_safe_imager(), x, 200.0f, 200.0f, 200.0f);
        const Chans free = through(make_imager(), x, 200.0f, 200.0f, 200.0f);
        for (int b = 0; b < 3; ++b) {
            const Image im = image_of(y, kBandHz[b][0], kBandHz[b][1]);
            CHECK(im.correlation >= 0.2, "side %g, band %d: correlation %g", side, b, im.correlation);
            CHECK(im.mono_loss_db < 3.0, "side %g, band %d: %g dB lost in mono", side, b, im.mono_loss_db);
        }
        // From an octave under the 150 Hz crossover, where its slope has let go of
        // the widened band.
        const double low = image_of(y, 30.0, 75.0).side_over_mid / image_of(x, 30.0, 75.0).side_over_mid;
        CHECK(std::fabs(low - 1.0) < 0.05, "the lows were widened: %.3f", low);
        // It does widen, as far as the floor lets it.
        CHECK(image_of(y, 250.0, 3000.0).side_over_mid > 1.05 * side, "side %g: nothing was widened", side);
        if (side > 0.45) CHECK(image_of(free, 250.0, 3000.0).correlation < 0.2, "the imager alone would pass too");
    }
}

void what_came_in_wide_stays() {
    const Chans x = pair(1.5, 48000);
    const Chans y = through(m2::make_safe_imager(), x, 100.0f, 200.0f, 200.0f);
    const Chans same = through(make_imager(), x, 100.0f, 100.0f, 100.0f);
    double worst = 0.0;
    // The first 50 ms say nothing of the image and let the width through.
    for (std::size_t i = 24000; i < x[0].size(); ++i) worst = std::max(worst, std::fabs(double(y[0][i]) - same[0][i]));
    CHECK(worst < 1e-4, "neither widened nor narrowed: %g", worst);
}

void otherwise_it_is_the_imager() {
    const Chans x = pair(0.2, 48000);
    const Chans y = through(m2::make_safe_imager(), x, 40.0f, 130.0f, 150.0f);
    const Chans same = through(make_imager(), x, 40.0f, 130.0f, 150.0f);
    double worst = 0.0;
    for (std::size_t c = 0; c < 2; ++c)
        for (std::size_t i = 0; i < x[c].size(); ++i) worst = std::max(worst, std::fabs(double(y[c][i]) - same[c][i]));
    CHECK(worst < 1e-6, "under the floor: %g", worst);
}

void one_output_for_any_block() {
    const Chans x = pair(0.6, 48000);
    const auto run = [&x](std::uint32_t block) {
        auto p = m2::make_safe_imager();
        p->set_param(imager::kWidthMid, 180.0f);
        CHECK(p->prepare(kFs, 512, 2));
        return render(*p, x, block);
    };
    const Chans a = run(128), b = run(512), c = run(100);
    bool same = true;
    for (std::size_t i = 0; i < x[0].size(); ++i) same = same && a[0][i] == b[0][i];
    CHECK(same, "blocks of 128 and 512 differ");
    double worst = 0.0;
    for (std::size_t i = 0; i < x[0].size(); ++i) worst = std::max(worst, std::fabs(double(a[0][i]) - c[0][i]));
    CHECK(worst < 1e-5, "a block off the control grid: %g", worst);
}

// The same programme after silence is held back the same: a host that ran the
// stage before play renders what a fresh one does. The lead is whole control
// periods, so the clocks agree.
void silence_before_does_not_count() {
    const Chans x = pair(0.7, 48000);
    const std::size_t lead = 40 * 256;
    Chans late = zeros(x[0].size() + lead);
    for (std::size_t c = 0; c < 2; ++c) std::copy(x[c].begin(), x[c].end(), late[c].begin() + lead);
    const Chans a = through(m2::make_safe_imager(), x, 100.0f, 200.0f, 200.0f);
    const Chans b = through(m2::make_safe_imager(), late, 100.0f, 200.0f, 200.0f);
    double worst = 0.0;
    for (std::size_t c = 0; c < 2; ++c)
        for (std::size_t i = 0; i < x[c].size(); ++i)
            worst = std::max(worst, std::fabs(double(b[c][i + lead]) - a[c][i]));
    CHECK(worst < 1e-9, "%g apart", worst);
}

}  // namespace

int main() {
    silence_before_does_not_count();
    widening_stops_at_the_floor();
    what_came_in_wide_stays();
    otherwise_it_is_the_imager();
    one_output_for_any_block();
    return finish("mastering2 image");
}
