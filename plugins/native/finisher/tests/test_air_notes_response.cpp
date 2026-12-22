// SPDX-License-Identifier: GPL-3.0-or-later
//
// ADR-0356 section 19 (plan finisher.role_rack 11h, section 7), the Master's
// Air and Notes and the shared high cut, as stages, at 44.1, 48 and 96 kHz:
//   (1) high cut: the settled response equals the cascade of matched
//       Butterworth sections within 0.05 dB (down to -60 dB); -3 dB at the
//       corner; 12/24/48 dB per octave well above it; an "on" corner above
//       0.45 fs is that corner; "Off" (22 kHz) never runs;
//   (2) air: shelf times cut equal the matched formula within 0.05 dB; the
//       shelf meets its analog prototype at the corner and in the passband;
//   (3) notes at their limits (40 Hz Q 12 +9 dB, 16 kHz Q 0.5 -12 dB) and all
//       four together: the matched cascade within 0.05 dB;
//   (4) a step of any value glides: no sample step of (out - in) around the
//       change over twice the steady one;
//   (5) neutral after a use: idle once the 20 ms are over, the buffer
//       untouched to the bit; NaN/Inf in, finite out; a full-scale square
//       stays finite; process() never allocates.
#include <cmath>
#include <cstdio>
#include <limits>

#include "check.h"
#include "s19_measure.h"
#include "sonora/finisher/modern/air.h"
#include "sonora/finisher/modern/notes.h"

S19_COUNT_ALLOCATIONS

namespace m = sonora::finisher::modern;
namespace dsp = sonora::dsp;
using namespace s19_test;

namespace {

constexpr double kRates[] = {44100.0, 48000.0, 96000.0};
constexpr std::size_t kIr = 1u << 16, kSettle = 8192;
constexpr double kTolDb = 0.05, kFloorDb = -60.0;

int order_of(m::HighCutSlope s) { return s == m::HighCutSlope::Db12 ? 2 : s == m::HighCutSlope::Db24 ? 4 : 8; }

std::complex<double> cut_ref(const m::HighCutAsk& a, double hz, double rate) {
    if (m::high_cut_neutral(a)) return 1.0;
    dsp::FilterSpec specs[5];
    const double f = std::min(static_cast<double>(a.hz), 0.45 * rate);
    const int n = dsp::butterworth_sections(order_of(a.slope), false, f, specs);
    std::complex<double> h = 1.0;
    for (int k = 0; k < n; ++k) h *= matched(specs[k], hz, rate);
    return h;
}

// Worst |measured - formula| in dB where the formula is above the floor.
template <class Ref>
double worst_db(const std::vector<float>& ir, double rate, Ref&& ref) {
    double worst = 0.0;
    for (double f : log_freqs(20.0, 0.48 * rate, 48)) {
        const double r = db(std::abs(ref(f)));
        if (r < kFloorDb) continue;
        worst = std::max(worst, std::fabs(db(std::abs(dft_at(ir, f, rate))) - r));
    }
    return worst;
}

std::vector<float> cut_ir(const m::HighCutAsk& a, double rate) {
    m::HighCutStage s;
    if (!s.prepare(rate, 1)) return {};
    return settled_ir([&](float* const* io, std::uint32_t n, std::size_t) { s.process(io, n, a); }, kIr, kSettle,
                      {1.0f})[0];
}

int test_high_cut() {
    for (double rate : kRates)
        for (auto slope : {m::HighCutSlope::Db12, m::HighCutSlope::Db24, m::HighCutSlope::Db48})
            for (float hz : {4000.0f, 9000.0f, 17500.0f, 21000.0f}) {
                const m::HighCutAsk a{hz, slope};
                const std::vector<float> ir = cut_ir(a, rate);
                CHECK(!ir.empty());
                const double w = worst_db(ir, rate, [&](double f) { return cut_ref(a, f, rate); });
                CHECK_LE(w, kTolDb, "high cut vs matched Butterworth, dB");
                const double f0 = std::min(static_cast<double>(hz), 0.45 * rate);
                CHECK_LE(std::fabs(db(std::abs(dft_at(ir, f0, rate))) + 3.0103), 0.05, "high cut -3 dB at the corner");
                if (hz == 4000.0f && rate == 96000.0) {
                    // Two octaves up and three: the asymptote, 6 dB per order.
                    const double drop = db(std::abs(dft_at(ir, 16000.0, rate))) - db(std::abs(dft_at(ir, 32000.0, rate)));
                    std::printf("  high cut %d dB/oct at 4 kHz, 96 kHz: 16->32 kHz %.2f dB\n", 6 * order_of(slope), drop);
                    CHECK_LE(std::fabs(drop - 6.0206 * order_of(slope)), 1.5, "high cut slope per octave");
                }
            }
    // Off is never clamped and never run: the buffer is untouched.
    for (double rate : kRates) {
        m::HighCutStage s;
        CHECK(s.prepare(rate, 2));
        Planar x = sine(1000.0, 0.5, 4096, rate, 2), y = x;
        run_blocks(y, [&](float* const* io, std::uint32_t n, std::size_t) {
            s.process(io, n, {m::kHighCutOffHz, m::HighCutSlope::Db48});
        });
        CHECK(x == y && s.idle());
    }
    return 0;
}

int test_air() {
    for (double rate : kRates)
        for (float db_ : {6.0f, -12.0f, 2.5f})
            for (float hz : {4000.0f, 12000.0f, 16000.0f}) {
                m::AirStage s;
                CHECK(s.prepare(rate, 1));
                m::AirAsk a;
                a.db = db_, a.hz = hz, a.cut = {db_ < 0.0f ? 18000.0f : m::kHighCutOffHz, m::HighCutSlope::Db24};
                const std::vector<float> ir =
                    settled_ir([&](float* const* io, std::uint32_t n, std::size_t) { s.process(io, n, a); }, kIr, kSettle,
                               {1.0f})[0];
                const double f0 = std::min(static_cast<double>(hz), 0.45 * rate);
                const dsp::FilterSpec shelf{dsp::Shape::HighShelf, f0, 0.7071067811865476, db_};
                const double w =
                    worst_db(ir, rate, [&](double f) { return matched(shelf, f, rate) * cut_ref(a.cut, f, rate); });
                CHECK_LE(w, kTolDb, "air vs matched shelf x cut, dB");
                if (m::high_cut_neutral(a.cut)) {
                    // Matched: the analog shelf at the corner and in the passband.
                    for (double f : {100.0, 1000.0, f0}) {
                        const double e = db(std::abs(dft_at(ir, f, rate))) - db(std::abs(dsp::analog_response(shelf, f)));
                        CHECK_LE(std::fabs(e), 0.05, "air shelf vs analog prototype, dB");
                    }
                }
            }
    return 0;
}

int test_notes() {
    const m::NoteAsk limits[] = {{40.0f, 9.0f, 12.0f}, {16000.0f, -12.0f, 0.5f}, {1000.0f, 6.0f, 2.0f}, {127.0f, -3.3f, 4.0f}};
    for (double rate : kRates) {
        // One at a time in slot 0, then all four together.
        for (int k = -1; k < 4; ++k) {
            m::NotesStage s;
            CHECK(s.prepare(rate, 1));
            m::NotesAsk a;
            if (k < 0) {
                for (std::uint32_t n = 0; n < m::kNoteCount; ++n) a.notes[n] = limits[n];
            } else {
                a.notes[0] = limits[k];
            }
            // A Q 12 bell at 40 Hz rings for seconds: 4 x the IR so its tail is gone.
            const std::vector<float> ir =
                settled_ir([&](float* const* io, std::uint32_t n, std::size_t) { s.process(io, n, a); }, 4 * kIr, kSettle,
                           {1.0f})[0];
            const double w = worst_db(ir, rate, [&](double f) {
                std::complex<double> h = 1.0;
                for (const m::NoteAsk& n : a.notes)
                    if (n.db != 0.0f) h *= matched({dsp::Shape::Peak, n.hz, n.q, n.db}, f, rate);
                return h;
            });
            if (w > kTolDb) std::printf("  notes case %d at %.0f Hz: %.4f dB\n", k, rate, w);
            CHECK_LE(w, kTolDb, "notes vs matched bells, dB");
            for (const m::NoteAsk& n : a.notes)
                if (n.db != 0.0f && k >= 0)
                    CHECK_LE(std::fabs(db(std::abs(dft_at(ir, n.hz, rate))) - n.db), 0.05, "bell gain at its centre");
        }
    }
    return 0;
}

// (4) One stage, one value stepped at block 40 and back at block 80.
template <class Stage, class Ask>
int check_glide(const char* what, double hz, const Ask& before, const Ask& after) {
    constexpr double rate = 48000.0;
    Stage s;
    CHECK(s.prepare(rate, 2));
    const Planar x = sine(hz, 0.5, 120 * kBlock, rate, 2, 0.3);
    Planar y = x;
    run_blocks(y, [&](float* const* io, std::uint32_t n, std::size_t b) { s.process(io, n, b >= 40 && b < 80 ? after : before); });
    // Steady: the last 10 blocks of each setting.
    const double steady = std::max({max_step(x, y, 0, 30 * kBlock, 40 * kBlock), max_step(x, y, 0, 70 * kBlock, 80 * kBlock),
                                    max_step(x, y, 0, 110 * kBlock, 120 * kBlock)});
    const double change = std::max(max_step(x, y, 0, 40 * kBlock - 8, 50 * kBlock), max_step(x, y, 0, 80 * kBlock - 8, 90 * kBlock));
    std::printf("  glide %-28s steady %.5f, around the change %.5f\n", what, steady, change);
    CHECK_LE(change, 2.0 * steady + 1e-6, what);
    return 0;
}

int test_glides() {
    m::AirAsk air0, air1, air2;
    air1.db = 6.0f;
    air2.db = 6.0f, air2.hz = 5000.0f;
    m::AirAsk cut0, cut1, cut2;
    cut1.cut = {6000.0f, m::HighCutSlope::Db48};
    cut2.cut = {6000.0f, m::HighCutSlope::Db12};
    m::NotesAsk n0, n1, n2;
    n1.notes[1] = {1000.0f, 9.0f, 4.0f};
    n2.notes[1] = {3000.0f, -12.0f, 1.0f};
    int failed = 0;
    failed += check_glide<m::AirStage>("air on/off", 4000.0, air0, air1);
    failed += check_glide<m::AirStage>("air corner", 4000.0, air1, air2);
    failed += check_glide<m::AirStage>("high cut on/off", 5000.0, cut0, cut1);
    failed += check_glide<m::AirStage>("high cut slope", 5000.0, cut1, cut2);
    failed += check_glide<m::NotesStage>("note on/off", 1100.0, n0, n1);
    failed += check_glide<m::NotesStage>("note to note", 1100.0, n1, n2);
    return failed;
}

int test_neutral_after_use_and_faults() {
    for (std::uint32_t ch : {1u, 2u}) {
        m::AirStage air;
        m::NotesStage notes;
        CHECK(air.prepare(48000.0, ch) && notes.prepare(48000.0, ch));
        m::AirAsk on;
        on.db = -6.0f, on.cut = {9000.0f, m::HighCutSlope::Db24};
        m::NotesAsk non;
        non.notes[2].db = 9.0f;
        const Planar x = sine(3000.0, 0.5, 40 * kBlock, 48000.0, ch);
        Planar y = x;
        g_counting = true;
        run_blocks(y, [&](float* const* io, std::uint32_t n, std::size_t b) {
            air.process(io, n, b < 10 ? on : m::AirAsk{});
            notes.process(io, n, b < 10 ? non : m::NotesAsk{});
        });
        g_counting = false;
        CHECK(g_allocations.load() == 0);
        // 20 ms = 3.75 blocks after block 10: idle, and the tail untouched.
        CHECK(air.idle() && notes.idle());
        for (std::uint32_t c = 0; c < ch; ++c)
            CHECK(std::equal(y[c].begin() + 16 * kBlock, y[c].end(), x[c].begin() + 16 * kBlock));
        // NaN and Inf in: finite out; a full-scale square: finite and bounded.
        Planar f = sine(500.0, 1.0, 8 * kBlock, 48000.0, ch);
        for (auto& c : f) {
            for (std::size_t i = 0; i < c.size(); ++i) c[i] = c[i] >= 0.0f ? 1.0f : -1.0f;
            c[100] = std::numeric_limits<float>::quiet_NaN();
            c[300] = std::numeric_limits<float>::infinity();
        }
        run_blocks(f, [&](float* const* io, std::uint32_t n, std::size_t) {
            air.process(io, n, on);
            notes.process(io, n, non);
        });
        double peak = 0.0;
        for (const auto& c : f)
            for (float v : c) {
                CHECK(std::isfinite(v));
                peak = std::max(peak, static_cast<double>(std::fabs(v)));
            }
        CHECK_LE(peak, 8.0, "full-scale square through air and a +9 dB bell");
    }
    return 0;
}

}  // namespace

int main() {
    int failed = 0;
    failed += test_high_cut();
    failed += test_air();
    failed += test_notes();
    failed += test_glides();
    failed += test_neutral_after_use_and_faults();
    if (failed == 0) std::printf("native_finisher_air_notes_response: ok\n");
    return failed;
}
