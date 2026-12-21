// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Modern tonal stage's measured response (plan finisher.role_rack S2b;
// ADR-0356 sections 11.1 and 11.2):
//   - per role, with and without the recording taste entries, the stage's
//     measured magnitude (periodic pink noise, 1/3-octave bands) matches the
//     profile's curve (the analog prototypes of its HPF and taste sections)
//     within +-0.5 dB for bands centred 40 Hz-16 kHz and +-1 dB elsewhere;
//   - the recording entries are absent unless asked for;
//   - the A.9 rails, applied by the design and measured: a sub-60 Hz boost
//     without its HPF is dropped, the sub boosts are scaled to
//     low_boost_max_db, a boost inside a cut band is dropped; per role the
//     cut bands measure no boost.
// The noise is periodic in the FFT frame, so after one period of settling
// the response is exact per bin: no statistical tolerance hides an error.
#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdio>
#include <string>
#include <vector>

#include "check.h"
#include "sonora/dsp/fft.h"
#include "sonora/finisher/modern/seed.h"
#include "sonora/finisher/modern/taste_layer.h"
#include "sonora/finisher/modern/tonal_profile.h"

namespace fin = sonora::finisher;
namespace m = sonora::finisher::modern;

namespace {

constexpr double kRate = 48000.0;
constexpr std::uint32_t kN = 65536;  // 0.73 Hz per bin
constexpr std::uint32_t kBlock = 64;
constexpr double kPi = 3.14159265358979323846;

struct Measure {
    sonora::dsp::Fft fft;
    std::vector<double> x;                    // one period, time domain
    std::vector<std::complex<double>> X;      // its spectrum

    bool init() {
        if (!fft.prepare(kN)) return false;
        std::vector<std::complex<double>> s(kN);
        std::uint64_t seed = 12345u;
        for (std::uint32_t k = 1; k < kN / 2; ++k) {
            seed = seed * 6364136223846793005ULL + 1442695040888963407ULL;
            const double ph = 2.0 * kPi * static_cast<double>(seed >> 11) / 9007199254740992.0;
            const double f = k * kRate / kN;
            s[k] = std::polar(1.0 / std::sqrt(f), ph);  // pink: power ~ 1/f
            s[kN - k] = std::conj(s[k]);
        }
        fft.inverse(s.data());
        double peak = 0.0;
        for (const auto& v : s) peak = std::max(peak, std::abs(v.real()));
        x.resize(kN);
        for (std::uint32_t i = 0; i < kN; ++i) x[i] = 0.25 * s[i].real() / peak;
        X.assign(x.begin(), x.end());
        fft.forward(X.data());
        return true;
    }

    // H per bin of the layer at `key` (stereo; both channels must agree).
    bool response(m::TasteLayer& layer, std::vector<std::complex<double>>& H) {
        std::vector<float> l(2 * kN), r(2 * kN);
        for (std::uint32_t i = 0; i < 2 * kN; ++i) l[i] = r[i] = static_cast<float>(x[i % kN]);
        for (std::uint32_t at = 0; at < 2 * kN; at += kBlock) {
            float* io[2] = {l.data() + at, r.data() + at};
            layer.process(io, kBlock);
        }
        std::vector<std::complex<double>> Y(kN);
        for (std::uint32_t i = 0; i < kN; ++i) {
            if (l[kN + i] != r[kN + i]) return false;
            Y[i] = l[kN + i];
        }
        fft.forward(Y.data());
        H.assign(kN / 2, {1.0, 0.0});
        for (std::uint32_t k = 1; k < kN / 2; ++k) H[k] = Y[k] / X[k];
        return true;
    }
};

// 1/3-octave band (centre fc), pink-weighted: the measured level and the
// design's target level over the same bins.
struct Band {
    double fc, measured_db, target_db;
};

std::vector<Band> bands(const Measure& ms, const std::vector<std::complex<double>>& H, const m::TonalDesign& d) {
    std::vector<Band> out;
    for (int n = 13; n <= 43; ++n) {  // 20 Hz .. 20 kHz
        const double fc = std::pow(10.0, n / 10.0);
        const double lo = fc * std::pow(2.0, -1.0 / 6.0), hi = fc * std::pow(2.0, 1.0 / 6.0);
        double px = 0.0, py = 0.0, pt = 0.0;
        for (std::uint32_t k = 1; k < kN / 2; ++k) {
            const double f = k * kRate / kN;
            if (f < lo || f >= hi) continue;
            const double w = std::norm(ms.X[k]);
            px += w;
            py += w * std::norm(H[k]);
            pt += w * std::pow(10.0, m::target_db(d, f) / 10.0);
        }
        if (px > 0.0) out.push_back({fc, 10.0 * std::log10(py / px), 10.0 * std::log10(pt / px)});
    }
    return out;
}

double tolerance(double fc) { return fc >= 40.0 && fc <= 16000.0 ? 0.5 : 1.0; }

const m::SeedProfile* role(std::size_t i) {
    const auto& e = m::seed_entries(fin::Variant::Track);
    const std::size_t at = m::seed_generic_count(fin::Variant::Track) + i;
    return at < e.size() ? &e[at] : nullptr;
}

int check_design(Measure& ms, const std::string& what, const m::TonalDesign& d, double* worst = nullptr) {
    m::TasteLayer layer;
    CHECK(layer.prepare({m::TonalDesign{}, d}, kRate, 2));
    layer.snap(1);
    std::vector<std::complex<double>> H;
    CHECK(ms.response(layer, H));
    double err = 0.0;
    for (const Band& b : bands(ms, H, d)) {
        const double e = std::abs(b.measured_db - b.target_db);
        err = std::max(err, e);
        if (e > tolerance(b.fc))
            std::fprintf(stderr, "%s: %.0f Hz measured %.2f dB, profile %.2f dB\n", what.c_str(), b.fc,
                         b.measured_db, b.target_db);
        CHECK_LE(e, tolerance(b.fc), "band error dB");
    }
    if (worst != nullptr) *worst = err;
    return 0;
}

int test_roles_match_profile(Measure& ms) {
    const std::size_t n = m::seed_entries(fin::Variant::Track).size() - m::seed_generic_count(fin::Variant::Track);
    CHECK(n >= 8);
    for (std::size_t i = 0; i < n; ++i) {
        const m::SeedProfile& r = *role(i);
        for (bool rec : {false, true}) {
            m::TonalRails rails;
            const m::TonalDesign d = m::design_tonal(r.tonal, rec, &rails);
            double worst = 0.0;
            if (check_design(ms, r.profile.id + (rec ? " +recording" : ""), d, &worst) != 0) return 1;
            // The shipped data passes the validator: the rails change nothing.
            // Rails 1 and 2 change nothing; rail 3 (measured) may trim a
            // shelf that spills into a cut band's edge, printed.
            CHECK(rails.dropped == 0 && !rails.scaled && rails.sub_boost_db <= r.tonal.low_boost_max_db);
            for (const m::CutBand& c : r.tonal.cut)
                CHECK_LE(m::max_db_in(d, c.lo_hz, c.hi_hz), m::kCutToleranceDb, "cut band design level dB");
            std::printf("  %-18s %-10s worst band error %.3f dB, sub boost %.1f of %.1f dB%s\n",
                        r.profile.id.c_str(), rec ? "+recording" : "generic", worst, rails.sub_boost_db,
                        r.tonal.low_boost_max_db, rails.cut_scaled ? ", cut rail trimmed a boost" : "");
        }
    }
    return 0;
}

// Recording entries only on request: with them off, no section of a
// recording entry is on; with them on, every one is.
int test_recording_entries_gated() {
    const std::size_t n = m::seed_entries(fin::Variant::Track).size() - m::seed_generic_count(fin::Variant::Track);
    for (std::size_t i = 0; i < n; ++i) {
        const m::ModernTonal& t = role(i)->tonal;
        const m::TonalDesign off = m::design_tonal(t, false), on = m::design_tonal(t, true);
        for (std::size_t e = 0; e < t.taste.size(); ++e) {
            const bool rec = t.taste[e].origin == m::TasteOrigin::Recording;
            CHECK(off[e + 1].on == !rec);
            CHECK(on[e + 1].on);
        }
        CHECK(off[0].on == (t.hpf_hz > 0.0) && on[0].on == off[0].on);
    }
    return 0;
}

// A cut band never measures a boost, per role, recording entries on.
int test_cut_bands_measured(Measure& ms) {
    const std::size_t n = m::seed_entries(fin::Variant::Track).size() - m::seed_generic_count(fin::Variant::Track);
    for (std::size_t i = 0; i < n; ++i) {
        const m::ModernTonal& t = role(i)->tonal;
        const m::TonalDesign d = m::design_tonal(t, true);
        m::TasteLayer layer;
        CHECK(layer.prepare({m::TonalDesign{}, d}, kRate, 2));
        layer.snap(1);
        std::vector<std::complex<double>> H;
        CHECK(ms.response(layer, H));
        double sub_max = -200.0;
        for (const Band& b : bands(ms, H, d)) {
            for (const m::CutBand& c : t.cut)
                if (b.fc >= c.lo_hz && b.fc <= c.hi_hz) CHECK_LE(b.measured_db, 0.0, "cut band gain dB");
            if (b.fc < m::kSubHz) sub_max = std::max(sub_max, b.measured_db);
        }
        // Printed, not gated: rail 2 counts boosts CENTRED under 60 Hz
        // (ADR-0356 11.1); a shelf or bell above 60 Hz spills below it.
        std::printf("  %-18s largest band under 60 Hz %+.1f dB (cap %.1f on centred boosts)\n",
                    role(i)->profile.id.c_str(), sub_max, t.low_boost_max_db);
    }
    return 0;
}

m::TasteEntry bell(double hz, double db, double q) {
    m::TasteEntry e;
    e.kind = m::BandKind::Bell;
    e.hz = hz;
    e.gain_db = db;
    e.q = q;
    return e;
}

// The rails on data the validator would refuse: the stage holds them anyway.
int test_rails(Measure& ms) {
    {   // Rail 1: a 40 Hz boost with no HPF (or one above 20 Hz) is dropped.
        m::ModernTonal t;
        t.low_boost_max_db = 12.0;
        t.taste = {bell(40.0, 6.0, 1.0), bell(1000.0, 3.0, 1.0)};
        m::TonalRails r;
        m::TonalDesign d = m::design_tonal(t, false, &r);
        CHECK(r.dropped == 1 && !d[1].on && d[2].on && r.sub_boost_db == 0.0);
        t.hpf_hz = 25.0;
        d = m::design_tonal(t, false, &r);
        CHECK(r.dropped == 1 && !d[1].on);
        t.hpf_hz = 20.0;
        d = m::design_tonal(t, false, &r);
        CHECK(r.dropped == 0 && d[1].on && d[0].on);
    }
    {   // Rail 2: 44 + 50 Hz, +8 dB each, cap 6: scaled to +3 each, measured.
        m::ModernTonal t;
        t.hpf_hz = 20.0;
        t.low_boost_max_db = 6.0;
        t.taste = {bell(44.0, 8.0, 2.5), bell(50.0, 8.0, 2.5)};
        m::TonalRails r;
        const m::TonalDesign d = m::design_tonal(t, false, &r);
        CHECK(r.scaled && std::abs(r.sub_boost_db - 6.0) < 1e-9);
        CHECK(std::abs(d[1].spec.gain_db - 3.0) < 1e-9 && std::abs(d[2].spec.gain_db - 3.0) < 1e-9);
        if (check_design(ms, "rail 2", d) != 0) return 1;
        CHECK(m::target_db(d, 47.0) <= 6.0 + 0.5);
        // A cap of 0 removes the sub boosts.
        t.low_boost_max_db = 0.0;
        const m::TonalDesign z = m::design_tonal(t, false, &r);
        CHECK(!z[1].on && !z[2].on && r.sub_boost_db == 0.0);
    }
    {   // Rail 3: a boost centred in a cut band is dropped; a cut stays.
        m::ModernTonal t;
        t.hpf_hz = 150.0;
        t.cut = {{20.0, 120.0}};
        t.taste = {bell(100.0, 4.0, 1.0), bell(100.0, -4.0, 1.0)};
        m::TonalRails r;
        const m::TonalDesign d = m::design_tonal(t, false, &r);
        CHECK(r.dropped == 1 && !d[1].on && d[2].on);
    }
    {   // Rail 3, measured: a +6 dB low shelf at 100 Hz, centred OUTSIDE the
        // 20-60 Hz cut band, lifts it by ~6 dB; the rail trims it until the
        // band is at 0 dB, the shelf stays (it is above the band), and the
        // measured 1/3-octave levels inside the band show no boost.
        m::ModernTonal t;
        t.cut = {{20.0, 60.0}};
        m::TasteEntry shelf = bell(100.0, 6.0, 0.7);
        shelf.kind = m::BandKind::LowShelf;
        t.taste = {shelf};
        m::TonalDesign raw{};
        raw[1].on = true;
        raw[1].spec = {sonora::dsp::Shape::LowShelf, 100.0, 0.7, 6.0};
        CHECK(m::max_db_in(raw, 20.0, 60.0) > 3.0);
        m::TonalRails r;
        const m::TonalDesign d = m::design_tonal(t, false, &r);
        CHECK(r.cut_scaled && r.dropped == 0);
        CHECK_LE(m::max_db_in(d, 20.0, 60.0), m::kCutToleranceDb, "cut band after rail 3 dB");
        CHECK(!d[1].on || d[1].spec.gain_db < 6.0);
        if (check_design(ms, "rail 3 measured", d) != 0) return 1;
        // With an HPF that removes the band, the same shelf is left alone.
        t.hpf_hz = 80.0;
        const m::TonalDesign h = m::design_tonal(t, false, &r);
        CHECK_LE(m::max_db_in(h, 20.0, 60.0), m::kCutToleranceDb, "cut band with HPF dB");
    }
    return 0;
}

}  // namespace

int main() {
    Measure ms;
    if (!ms.init()) return 1;
    int r = test_roles_match_profile(ms);
    r = r != 0 ? r : test_recording_entries_gated();
    r = r != 0 ? r : test_cut_bands_measured(ms);
    r = r != 0 ? r : test_rails(ms);
    if (r == 0) std::printf("test_native_finisher_modern_tonal_response: pass\n");
    return r;
}
