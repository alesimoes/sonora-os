// SPDX-License-Identifier: GPL-3.0-or-later
//
// The real Measurer on synthetic signals (plan finisher.role_rack, A1):
// loudness against the EBU level, the spectrum grid, stereo, sections, the
// refusals, and `compare` with a known EQ boost. Every report goes through
// the contract validator.
#include <cstdio>
#include <limits>

#include "measure_synth.h"
#include "sonora/analyze/measure/spectral_measurer.h"

namespace m = sonora::analyze::measure;
using mt::check;
using mt::near;

namespace {

constexpr int kRate = 48000;

m::MeasureReport measure_ok(const m::MeasureRequest& rq, const std::string& what) {
    m::SpectralMeasurer measurer;
    m::MeasureReport r;
    std::string error;
    const bool ok = measurer.measure(rq, r, error);
    check(ok, what + ": measures (" + error + ")");
    if (ok) mt::valid(r, what);
    return r;
}

double band_dbfs(const m::MeasureReport& r, int i) {
    return r.bands[i].level_db + r.loudness.integrated_lufs;
}

void sine_at_a_band_centre() {
    // A stereo sine at -23 dBFS peak per channel is -23.0 LUFS (EBU Tech 3341).
    const double amp = std::pow(10.0, -23.0 / 20.0);
    const double f = m::grid_center_hz(34);
    const auto s = mt::sine(6.0, kRate, f, amp);
    const auto x = mt::interleave(s, s);
    const auto r = measure_ok(mt::request(x, 2, kRate, "sine"), "sine");
    check(near(r.loudness.integrated_lufs, -23.0, 0.15), "sine: -23 dBFS stereo reads -23.0 LUFS");
    check(mt::strongest_band(r) == 34, "sine: strongest band is the one holding it");
    // Mean square of the sine is amp^2 / 2 in both channels.
    check(near(band_dbfs(r, 34), 10.0 * std::log10(amp * amp / 2.0), 0.3), "sine: band holds its power");
    check(near(r.loudness.crest_db, 3.01, 0.1), "sine: crest 3.01 dB");
    check(near(r.loudness.crest400_db, 3.01, 0.1), "sine: crest400 3.01 dB");
    check(near(r.loudness.true_peak_dbtp, -23.0, 0.3), "sine: true peak -23 dBTP");
    check(r.bands[10].cut_here && !r.bands[34].cut_here, "sine: far bands are cut_here, its own is not");
    check(!r.loudness.has_level_re_mix, "measure: no level re mix");
    for (const m::Band& b : r.bands) check(b.gain_db == 0.0, "measure: gain 0 in every band");
}

void pink_is_flat_per_band() {
    const auto l = mt::pink(mt::noise_seconds(), kRate, 11, 0.1);
    const auto r2 = mt::pink(mt::noise_seconds(), kRate, 12, 0.1);
    const auto x = mt::interleave(l, r2);
    const auto r = measure_ok(mt::request(x, 2, kRate, "pink"), "pink");
    // Equal power per 1/6 octave: bands 200 Hz - 10 kHz (i = 20..37) within 1.5 dB.
    double mean = 0.0;
    for (int i = 20; i <= 37; ++i) mean += r.bands[i].level_db;
    mean /= 18.0;
    for (int i = 20; i <= 37; ++i)
        check(near(r.bands[i].level_db, mean, 1.5), "pink: band " + std::to_string(i) + " flat");
    check(std::fabs(r.stereo.correlation) < 0.1, "pink: independent channels are uncorrelated");
    check(near(r.stereo.side_mid_db, 0.0, 1.0), "pink: independent channels, side = mid");
    check(r.loudness.crest_db > 8.0 && r.loudness.crest_db < 20.0, "pink: noise crest");
}

void stereo_relations() {
    const auto n = mt::pink(6.0, kRate, 5, 0.1);
    const auto same = measure_ok(mt::request(mt::interleave(n, n), 2, kRate, "same"), "same");
    check(near(same.stereo.correlation, 1.0, 1e-6), "identical channels: correlation 1");
    check(same.stereo.side_mid_db <= -90.0, "identical channels: no side");
    for (const m::StereoBand& b : same.stereo.bands)
        check(near(b.correlation, 1.0, 1e-6) && b.side_mid_db <= -90.0, "identical: band " + b.name);

    const auto neg = mt::scaled(n, -1.0);
    const auto anti = measure_ok(mt::request(mt::interleave(n, neg), 2, kRate, "anti"), "anti");
    check(near(anti.stereo.correlation, -1.0, 1e-6), "anti-correlated: correlation -1");
    check(anti.stereo.side_mid_db >= 90.0, "anti-correlated: all side");
    for (const m::StereoBand& b : anti.stereo.bands)
        check(near(b.correlation, -1.0, 1e-6) && b.side_mid_db >= 90.0, "anti: band " + b.name);

    // R = L / 2 is fully correlated but not mid-only: side/mid = (1/3)^2 = -9.54 dB.
    const auto half = measure_ok(mt::request(mt::interleave(n, mt::scaled(n, 0.5)), 2, kRate, "half"), "half");
    check(near(half.stereo.correlation, 1.0, 1e-6), "half-level copy: correlation 1");
    check(near(half.stereo.side_mid_db, -9.54, 0.05), "half-level copy: side/mid -9.54 dB");
    check(near(half.stereo.bands[2].side_mid_db, -9.54, 0.05), "half-level copy: band side/mid");

    const auto mono = measure_ok(mt::request(n, 1, kRate, "mono"), "mono");
    check(near(mono.stereo.correlation, 1.0, 1e-9) && mono.stereo.side_mid_db <= -90.0, "mono reads as no side");
    check(near(mono.loudness.integrated_lufs, same.loudness.integrated_lufs - 3.01, 0.1),
          "mono: one channel is 3 LU under the dual-mono pair");
}

void sections() {
    auto a = mt::sine(2.0, kRate, 440.0, 0.5);
    const auto b = mt::sine(2.0, kRate, 4000.0, 0.5);
    a.insert(a.end(), b.begin(), b.end());
    const auto x = mt::interleave(a, a);
    const auto whole = measure_ok(mt::request(x, 2, kRate, "w"), "whole");
    check(whole.sections.size() == 1 && whole.sections[0].start_s == 0.0 &&
              near(whole.sections[0].end_s, 4.0, 1e-9),
          "no sections: the whole signal as one");

    const auto second = measure_ok(mt::request(x, 2, kRate, "s", {{2.0, 4.0}}), "section");
    const int band = mt::strongest_band(second);
    check(std::fabs(m::grid_center_hz(band) / 4000.0 - 1.0) < 0.07, "section [2,4]: only the 4 kHz half");
    check(second.sections.size() == 1 && second.sections[0].frames == 2 * kRate, "section: frames recorded");

    const auto two = measure_ok(mt::request(x, 2, kRate, "s2", {{0.5, 1.5}, {2.5, 3.5}}), "two sections");
    check(two.sections.size() == 2 && two.sections[1].start_s == 2.5, "two sections recorded in order");
    // 440 Hz lies in band 27 (428-481 Hz), 4 kHz in band 46 (3836-4309 Hz); the
    // windows are equally long, so the two hold the same power.
    check(near(two.bands[27].level_db, two.bands[46].level_db, 1.0) &&
              two.bands[27].level_db > two.bands[36].level_db + 20.0,
          "two sections: both windows measured, the gap between them is not");
}

void refusals() {
    m::SpectralMeasurer measurer;
    m::MeasureReport r;
    std::string error;
    const auto s = mt::sine(2.0, kRate, 440.0, 0.5);
    const auto x = mt::interleave(s, s);
    check(!measurer.measure(mt::request(x, 2, kRate, "x", {{-1.0, 1.0}}), r, error) && !error.empty(),
          "negative start refused");
    check(!measurer.measure(mt::request(x, 2, kRate, "x", {{1.0, 0.5}}), r, error), "inverted window refused");
    check(!measurer.measure(mt::request(x, 2, kRate, "x", {{0.0, 3.0}}), r, error), "past the end refused");
    m::MeasureRequest empty;
    check(!measurer.measure(empty, r, error), "no audio refused");
    check(!measurer.measure(mt::request(x, 2, 100, "x"), r, error), "absurd rate refused");

    std::vector<float> bad = x;
    bad[10] = std::numeric_limits<float>::quiet_NaN();
    check(!measurer.measure(mt::request(bad, 2, kRate, "x"), r, error) &&
              error.find("non-finite") != std::string::npos,
          "NaN refused with its reason");
    bad[10] = std::numeric_limits<float>::infinity();
    check(!measurer.measure(mt::request(bad, 2, kRate, "x"), r, error), "Inf refused");
    const std::vector<float> three(3 * 48000, 0.1f);
    check(!measurer.measure(mt::request(three, 3, kRate, "x"), r, error), "3 channels refused");
    const std::vector<float> tiny(2 * 100, 0.1f);
    check(!measurer.measure(mt::request(tiny, 2, kRate, "x"), r, error), "section too short for a spectrum refused");
}

void silence_is_finite() {
    const std::vector<float> z(2 * kRate * 2, 0.0f);
    const auto r = measure_ok(mt::request(z, 2, kRate, "silence"), "silence");
    check(r.loudness.integrated_lufs <= -150.0 && r.loudness.crest_db == 0.0, "silence: floor, crest 0");
}

void crest400_takes_the_louder_half() {
    // 4 s of 0.4 s blocks: the loud half is a sine (crest 3.01 dB), the quiet
    // half is a sine plus one spike (a large crest) that must not count.
    std::vector<float> x = mt::sine(2.0, kRate, 440.0, 0.8);
    std::vector<float> q = mt::sine(2.0, kRate, 440.0, 0.01);
    for (std::size_t i = 0; i < q.size(); i += kRate / 5) q[i] = 0.05f;
    x.insert(x.end(), q.begin(), q.end());
    const auto r = measure_ok(mt::request(mt::interleave(x, x), 2, kRate, "c"), "crest400");
    check(near(r.loudness.crest400_db, 3.01, 0.2), "crest400: the quiet half is ignored");
    check(r.loudness.crest_db > r.loudness.crest400_db + 3.0, "crest400: whole-signal crest sees the spike");
}

void compare_with_a_known_boost() {
    const auto l = mt::pink(mt::noise_seconds(), kRate, 21, 0.1);
    const auto rr = mt::pink(mt::noise_seconds(), kRate, 22, 0.1);
    const auto eq = mt::Biquad::peaking(kRate, 1000.0, 1.0, 6.0);
    const auto xa = mt::interleave(l, rr);
    const auto xb = mt::interleave(mt::through(l, eq), mt::through(rr, eq));
    m::SpectralMeasurer measurer;
    m::MeasureReport r;
    m::CompareVerdict v;
    std::string error;
    check(measurer.compare_judged(mt::request(xa, 2, kRate, "a"), mt::request(xb, 2, kRate, "b"), r, v, error),
          "compare: runs (" + error + ")");
    mt::valid(r, "compare");
    check(r.kind == m::ReportKind::Compare && r.source == "a vs b", "compare: kind and label");
    check(r.tone.size() == 6, "compare: six tone bands");
    // gain moves B to A: where B is boosted the gain is negative. Differences
    // of band gains are the filter's own response, whatever the normalisation.
    const int hi = 34, lo = 20;   // 1016 Hz, 200 Hz
    const double expected = eq.response_db(kRate, m::grid_center_hz(hi)) - eq.response_db(kRate, m::grid_center_hz(lo));
    const double got = r.bands[lo].gain_db - r.bands[hi].gain_db;
    check(near(got, expected, 0.8), "compare: boost seen at the right size (" + std::to_string(got) + " vs " + std::to_string(expected) + ")");
    check(r.bands[hi].gain_db < -2.0, "compare: gain is negative where B is boosted");
    check(r.tone[3].delta_db > 1.5, "compare: mid tone delta up");
    check(r.tone[3].delta_db > r.tone[0].delta_db + 2.0 && r.tone[3].delta_db > r.tone[5].delta_db + 2.0,
          "compare: mid delta above sub and air");
    for (const m::ToneBand& t : r.tone) check(t.target_db == 0.0, "compare: tone target 0 (match A)");
    check(!v.pass && !v.failures.empty(), "compare: the boost fails the tolerances");

    // A against itself: nothing to correct, the verdict passes.
    m::MeasureReport same;
    check(measurer.compare_judged(mt::request(xa, 2, kRate, "a"), mt::request(xa, 2, kRate, "a2"), same, v, error),
          "compare: self");
    mt::valid(same, "self compare");
    for (const m::Band& b : same.bands) check(near(b.gain_db, 0.0, 1e-9), "self: gain 0");
    for (const m::ToneBand& t : same.tone) check(near(t.delta_db, 0.0, 1e-9), "self: tone 0");
    check(v.pass && v.failures.empty(), "self: within tolerance");

    // Matched gain: B at -6 dB is the same shape, so the same verdict as A.
    m::MeasureReport quiet;
    check(measurer.compare_judged(mt::request(xa, 2, kRate, "a"),
                                  mt::request(mt::scaled(xa, 0.5), 2, kRate, "b"), quiet, v, error),
          "compare: quiet copy");
    for (const m::Band& b : quiet.bands) check(near(b.gain_db, 0.0, 1e-6), "quiet copy: matched gain");

    check(!measurer.compare(mt::request(xa, 2, kRate, "a"), mt::request(xa, 2, 44100, "b"), r, error) &&
              error.find("sample rate") != std::string::npos,
          "compare: rate mismatch refused");
    check(!measurer.compare(mt::request(xa, 2, kRate, ""), mt::request(xa, 2, kRate, "b"), r, error),
          "compare: empty label refused");
}

void cut_here_is_never_boosted() {
    // B is A through a steep high-pass: the low bands of B are empty, A has
    // energy there, so the "gain that moves B to A" would be a huge boost.
    const auto n = mt::pink(mt::noise_seconds(), kRate, 31, 0.1);
    auto hp = n;
    for (int k = 0; k < 4; ++k) hp = mt::through(hp, mt::Biquad::highpass(kRate, 4000.0, 0.707));
    m::SpectralMeasurer measurer;
    m::MeasureReport r;
    std::string error;
    check(measurer.compare(mt::request(mt::interleave(n, n), 2, kRate, "a"),
                           mt::request(mt::interleave(hp, hp), 2, kRate, "b"), r, error),
          "highpass compare");
    mt::valid(r, "highpass compare");
    check(r.bands[6].cut_here, "high-passed B: low band is cut_here");
    check(r.bands[6].gain_db <= 0.0, "cut_here: never a boost");
    check(r.tone[0].cut_here == false, "A's sub band has energy: not cut_here (A is the reference)");
    // The other way round, A is the empty one: its low broad bands are cut_here.
    m::MeasureReport back;
    check(measurer.compare(mt::request(mt::interleave(hp, hp), 2, kRate, "a"),
                           mt::request(mt::interleave(n, n), 2, kRate, "b"), back, error),
          "reverse compare");
    mt::valid(back, "reverse compare");
    check(back.tone[0].cut_here && back.tone[0].delta_db <= 0.0, "empty reference band: tone cut_here, no boost");
}

}  // namespace

int main() {
    sine_at_a_band_centre();
    pink_is_flat_per_band();
    stereo_relations();
    sections();
    refusals();
    silence_is_finite();
    crest400_takes_the_louder_half();
    compare_with_a_known_boost();
    cut_here_is_never_boosted();
    if (mt::failures()) {
        std::fprintf(stderr, "%d check(s) failed\n", mt::failures());
        return 1;
    }
    std::puts("measure lib: ok");
    return 0;
}
