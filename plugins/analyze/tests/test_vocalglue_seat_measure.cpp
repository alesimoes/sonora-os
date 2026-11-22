// SPDX-License-Identifier: GPL-3.0-or-later
//
// The nine Seat features against signals whose answer is known (ADR-0312 §2,
// plan §7): a level difference set by loudness, a sine's crest factor
// (3.01 dB), a spectrum planted 6 dB over three third-octave bands (RMS
// sqrt(3/21 * 36 - (3/21 * 6)^2) = 2.10 dB against the curve), a reference
// that reproduces its own tone, equal-spectrum vocal and bed at known ratios
// (the partial-loudness formula gives 4.1 dB at +10 dB, 8.3 dB at 0 dB),
// sibilant bursts with and without a hot one, and the send, ducking and RT60
// plumbing. Refusals: a region under 4 s, silence, mismatched lengths.
#include <cstdio>

#include "seat_synth.h"

using namespace sonora::analyze;
using namespace sonora::analyze::seattest;
namespace vg = sonora::analyze::vocalglue;

namespace {

VocalSeatFeatures measure(const Buf& vocal, const Buf& bed, const vg::SeatTarget& target = vg::builtin_seat_target(),
                          const Buf* returns = nullptr, const Buf* unducked = nullptr, double rt60 = -1.0,
                          const Buf* raw = nullptr) {
    vg::SeatMeter m;
    std::string err;
    check(m.prepare(kRate, raw ? *raw : vocal, target, err), "prepare: " + err);
    vg::SeatSignals s;
    s.vocal = &vocal;
    s.bed = &bed;
    s.returns = returns;
    s.bed_unducked = unducked;
    s.rt60_s = rt60;
    VocalSeatFeatures f;
    check(m.measure(s, f, err), "measure: " + err);
    return f;
}

VoiceSpec steady(double seconds, std::uint64_t seed) {
    VoiceSpec v;
    v.seconds = seconds;
    v.on_s = seconds - 0.6;
    v.gap_s = 0.5;
    v.seed = seed;
    return v;
}

void test_level() {
    const Buf v = voice(steady(14.0, 3));
    for (double d : {2.0, -6.0, 9.0}) {
        const Buf b = scaled(pink(v.size(), 9), lufs(v) - d - lufs(pink(v.size(), 9)));
        const VocalSeatFeatures f = measure(v, b);
        check(f.vocal_to_bed_lu.valid && std::fabs(f.vocal_to_bed_lu.value - d) < 0.5,
              "vocal_to_bed " + std::to_string(f.vocal_to_bed_lu.value) + " for a set " + std::to_string(d) + " LU");
    }
}

void test_crest() {
    Buf sine(static_cast<std::size_t>(10.0 * kRate));
    for (std::size_t i = 0; i < sine.size(); ++i) sine[i] = static_cast<float>(0.1 * std::sin(2.0 * vgtest::kPi * 1000.0 * double(i) / kRate));
    const VocalSeatFeatures f = measure(sine, pink(sine.size(), 4));
    check(f.crest_db.valid && std::fabs(f.crest_db.value - 3.01) < 0.15, "a sine's crest is 3.01 dB: " + std::to_string(f.crest_db.value));
    const VocalSeatFeatures g = measure(voice(steady(14.0, 3)), pink(static_cast<std::size_t>(14.0 * kRate), 4));
    std::printf("seat measure: shaped-noise voice crest %.1f dB\n", g.crest_db.value);
    check(g.crest_db.valid && g.crest_db.value > 9.0 && g.crest_db.value < 15.0, "the synthetic voice's crest sits near the plan's 8-14 dB band");
}

void test_tonal() {
    const auto planted = [](double hz) { return target_db(hz) + ((hz >= 1782.0 && hz < 3564.0) ? 6.0 : 0.0); };
    VoiceSpec on_curve = steady(14.0, 5), off_curve = steady(14.0, 5);
    off_curve.shape = planted;
    const Buf bed = pink(static_cast<std::size_t>(14.0 * kRate), 6);
    const VocalSeatFeatures a = measure(voice(on_curve), bed);
    const VocalSeatFeatures b = measure(voice(off_curve), bed);
    std::printf("seat measure: tonal on the curve %.2f dB, planted +6 dB over three bands %.2f dB (expected 2.10)\n",
                a.tonal_rms_db.value, b.tonal_rms_db.value);
    check(a.tonal_rms_db.valid && a.tonal_rms_db.value < 1.0, "a voice on the curve is within 1 dB of it");
    check(b.tonal_rms_db.valid && std::fabs(b.tonal_rms_db.value - 2.10) < 0.5, "a planted 6 dB over three bands reads 2.1 dB RMS");

    // A reference of the planted tone makes that tone the target.
    vg::SeatTarget ref;
    std::string err;
    check(vg::reference_seat_target(voice(off_curve), kRate, ref, err), "reference target: " + err);
    check(ref.from_reference, "the target says it came from a reference");
    const VocalSeatFeatures c = measure(voice(off_curve), bed, ref);
    check(c.tonal_rms_db.valid && c.tonal_rms_db.value < 0.8, "a vocal against its own reference is within 0.8 dB: " + std::to_string(c.tonal_rms_db.value));
}

void test_sibilance() {
    const Buf bed = pink(static_cast<std::size_t>(20.0 * kRate), 6);
    VoiceSpec even;
    even.bursts = true;
    even.seed = 8;
    const Buf v_even = voice(even);
    VoiceSpec hot = even;
    hot.burst_gain = {1, 1, 1, 1, 1, 1, 1, 1, 1, 4};
    const Buf v_hot = voice(hot);
    const VocalSeatFeatures e = measure(v_even, bed), h = measure(v_hot, bed);
    std::printf("seat measure: sibilance even bursts %.1f dB, with a +12 dB burst %.1f dB\n", e.sibilance_db.value, h.sibilance_db.value);
    check(e.sibilance_db.valid && e.sibilance_db.value <= 6.0, "even bursts are green");
    check(h.sibilance_db.valid && h.sibilance_db.value > 6.0, "a +12 dB burst is over the 6 dB ceiling");
    const VocalSeatFeatures none = measure(voice(steady(14.0, 8)), pink(static_cast<std::size_t>(14.0 * kRate), 6));
    check(!none.sibilance_db.valid, "no sibilant frame: not judged, never a silent zero");
}

void test_masking() {
    const std::size_t n = static_cast<std::size_t>(14.0 * kRate);
    const auto flat = [](double) { return 0.0; };
    VoiceSpec vs = steady(14.0, 11);
    vs.shape = flat;
    const Buf v = voice(vs);
    const Buf b_raw = shaped_noise(n, 12, flat);
    double prev = 0.0;
    for (double smr : {20.0, 10.0, 0.0, -10.0}) {
        const Buf b = scaled(b_raw, lufs(v) - smr - lufs(b_raw));
        const double loss = measure(v, b).masking_loss_db.value;
        std::printf("seat measure: masking loss at %+.0f dB vocal over bed: %.2f dB\n", smr, loss);
        check(loss > prev, "masking loss grows as the bed rises");
        prev = loss;
        if (smr == 10.0) check(std::fabs(loss - 4.12) < 0.8, "at +10 dB the partial-loudness loss is about 4.1 dB");
        if (smr == 0.0) check(std::fabs(loss - 8.27) < 0.8, "at 0 dB it is about 8.3 dB");
    }
}

void test_plumbing() {
    const Buf v = voice(steady(14.0, 3));
    const Buf b = pink(v.size(), 4);
    const Buf ret = scaled(v, -12.0), unducked = scaled(b, 2.0);
    const VocalSeatFeatures f = measure(v, b, vg::builtin_seat_target(), &ret, &unducked, 0.9);
    check(f.direct_to_reverb_db.valid && std::fabs(f.direct_to_reverb_db.value - 12.0) < 0.05, "direct-to-reverb of a return 12 dB down is 12 dB");
    check(f.ducking_db.valid && std::fabs(f.ducking_db.value - 2.0) < 0.05, "ducking: the bed 2 dB louder before it is 2 dB of reduction");
    check(f.reverb_rt60_s.valid && f.reverb_rt60_s.value == 0.9, "the RT60 given is the RT60 reported");
    const VocalSeatFeatures g = measure(v, b);
    check(!g.direct_to_reverb_db.valid && !g.ducking_db.valid && !g.reverb_rt60_s.valid,
          "no send, no ducking, no RT60: the fields are not judged");
    const VocalSeatFeatures g2 = measure(v, b);
    check(g.vocal_to_bed_lu.value == g2.vocal_to_bed_lu.value && g.tonal_rms_db.value == g2.tonal_rms_db.value &&
              g.masking_loss_db.value == g2.masking_loss_db.value,
          "the same signals give the same figures");
}

void test_refusals() {
    vg::SeatMeter m;
    std::string err;
    check(!m.prepare(kRate, Buf(static_cast<std::size_t>(3.0 * kRate), 0.1f), vg::builtin_seat_target(), err) &&
              err.find("shorter than 4 s") != std::string::npos,
          "a region under 4 s is refused: " + err);
    err.clear();
    check(!m.prepare(kRate, Buf(static_cast<std::size_t>(6.0 * kRate), 0.0f), vg::builtin_seat_target(), err) &&
              err.find("no voice") != std::string::npos,
          "silence has no voice: " + err);
    const Buf v = voice(steady(8.0, 3));
    check(m.prepare(kRate, v, vg::builtin_seat_target(), err), "prepare");
    vg::SeatSignals s;
    const Buf shortbed(1000, 0.0f);
    s.vocal = &v;
    s.bed = &shortbed;
    VocalSeatFeatures f;
    check(!m.measure(s, f, err) && err.find("length of the analysed region") != std::string::npos, "a bed of another length is refused");
}

}  // namespace

int main() {
    test_level();
    test_crest();
    test_tonal();
    test_sibilance();
    test_masking();
    test_plumbing();
    test_refusals();
    if (failures()) std::fprintf(stderr, "%d check(s) failed\n", failures());
    return failures() ? 1 : 0;
}
