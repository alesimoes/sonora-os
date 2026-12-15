// SPDX-License-Identifier: GPL-3.0-or-later
//
// Spectral match gain file and sidecar codecs (ADR-0379 §5): exact round trip;
// truncated, altered, out-of-range and unknown content refused with a reason.
#include <cmath>
#include <cstdio>
#include <string>

#include "sonora/spectral_match/sidecar.h"

using namespace sonora::spectral_match;

namespace {

int g_fail = 0;
void check(bool ok, const std::string& what) {
    if (!ok) std::fprintf(stderr, "FAIL: %s\n", what.c_str()), ++g_fail;
}

void test_gain_file() {
    GainCurve g = flat_curve(44100.0);
    for (std::size_t k = 0; k < kBins; ++k) g.gain_db[k] = static_cast<float>(-24.0 + 36.0 * double(k % 97) / 96.0);
    const std::string bytes = encode_gain_file(g);
    check(bytes.size() == 20 + kBins * 4, "size is header plus float32 bins");
    GainCurve back;
    std::string why;
    check(decode_gain_file(bytes, back, why) && back.gain_db == g.gain_db && back.sample_rate == 44100.0, "exact round trip: " + why);
    check(!decode_gain_file(bytes.substr(0, bytes.size() - 4), back, why) && !why.empty(), "truncated is refused");
    check(!decode_gain_file(bytes + "x", back, why), "trailing bytes are refused");
    std::string bad = bytes;
    bad[0] = 'X';
    check(!decode_gain_file(bad, back, why), "wrong magic is refused");
    bad = bytes;
    bad[4] = 2;
    check(!decode_gain_file(bad, back, why), "unknown version is refused");
    bad = bytes;
    const float big = 30.0f;
    for (int i = 0; i < 4; ++i) bad[20 + std::size_t(i)] = reinterpret_cast<const char*>(&big)[i];
    check(!decode_gain_file(bad, back, why) && why.find("outside") != std::string::npos, "a gain over the limit is refused, not clamped");
    const float nan = std::nanf("");
    for (int i = 0; i < 4; ++i) bad[20 + std::size_t(i)] = reinterpret_cast<const char*>(&nan)[i];
    check(!decode_gain_file(bad, back, why), "NaN is refused");
}

void test_sidecar() {
    Sidecar s;
    s.source_wav = "Guitar bounce.wav";
    s.matched_wav = "Guitar bounce matched.wav";
    s.gain_file = "Guitar bounce matched.gain";
    s.reference_name = "ref \"A\".wav";
    s.phase = Phase::Linear;
    s.tolerance_db = 2.0;
    s.residual_db = 1.2345678901234567;
    s.passes = 17;
    s.within_tolerance = true;
    s.clamped_bins = 12;
    s.sample_rate = 48000.0;
    Sidecar back;
    std::string why;
    const std::string j = encode_sidecar(s);
    check(decode_sidecar(j, back, why), "decodes: " + why);
    check(back.source_wav == s.source_wav && back.reference_name == s.reference_name && back.phase == Phase::Linear && back.passes == 17 &&
              back.residual_db == s.residual_db && back.within_tolerance && back.clamped_bins == 12 && back.tolerance_db == 2.0,
          "every field survives");
    std::string x = j;
    x.replace(x.find("\"passes\":17"), 11, "\"passes\":51");
    check(!decode_sidecar(x, back, why) && why.find("passes") != std::string::npos, "more than 50 passes is refused");
    x = j;
    x.replace(x.find("linear"), 6, "weird");
    check(!decode_sidecar(x, back, why), "unknown phase refused");
    check(!decode_sidecar(j.substr(0, j.size() - 1), back, why), "truncated JSON refused");
    x = j;
    x.insert(x.size() - 1, ",\"extra\":1");
    check(!decode_sidecar(x, back, why), "an unknown key is refused");
    x = j;
    x.replace(x.find("\"fft_size\":131072"), 17, "\"fft_size\":65536");
    check(!decode_sidecar(x, back, why), "another FFT size is refused");
    x = j;
    x.replace(x.find("sonora.spectral_match/2"), 23, "sonora.spectral_match/9");
    check(!decode_sidecar(x, back, why) && why.find("schema") != std::string::npos, "unknown schema is refused");
}

// Schema 2 (owner, 2026-12-15): the matched range, the floor, every capped line
// with the gain it asked for, and the runs left flat survive the round trip;
// lists of unequal length or a "capped" line inside the limits are refused.
void test_sidecar_capped_lines() {
    Sidecar s;
    s.source_wav = "a.wav", s.matched_wav = "b.wav", s.gain_file = "b.spectral.f32", s.reference_name = "r.wav";
    s.capped = {{1239.5, 17.25, 12.0}, {1545.0, 14.0, 12.0}, {31.0, -30.5, -24.0}};
    s.floor_runs = {{7000.0, 7500.0}};
    const std::string j = encode_sidecar(s);
    Sidecar back;
    std::string why;
    check(decode_sidecar(j, back, why), "schema 2 decodes: " + why);
    check(back.match_low_hz == 25.0 && back.match_high_hz == 16000.0 && back.floor_db == kSourceFloorDb, "the range and floor survive");
    check(back.capped.size() == 3 && back.capped[0].hz == 1239.5 && back.capped[0].requested_db == 17.25 && back.capped[0].achieved_db == 12.0 &&
              back.capped[2].requested_db == -30.5,
          "every capped line keeps its frequency, asked gain and held gain");
    check(back.floor_runs.size() == 1 && back.floor_runs[0].first == 7000.0 && back.floor_runs[0].second == 7500.0, "the floor runs survive");
    std::string x = j;
    x.replace(x.find("\"capped_achieved_db\":[12,"), 25, "\"capped_achieved_db\":[");
    check(!decode_sidecar(x, back, why), "lists of different length are refused");
    x = j;
    x.replace(x.find("17.25"), 5, "11.25");
    check(!decode_sidecar(x, back, why) && why.find("capped") != std::string::npos, "a line that asked inside the limits is not a capped line");
    Sidecar empty;
    check(decode_sidecar(encode_sidecar(empty), back, why) && back.capped.empty() && back.floor_runs.empty(), "empty lists round-trip");
}

}  // namespace

int main() {
    test_gain_file();
    test_sidecar();
    test_sidecar_capped_lines();
    if (g_fail == 0) std::puts("dsp_spectral_match_sidecar: ok");
    return g_fail == 0 ? 0 : 1;
}
