// SPDX-License-Identifier: GPL-3.0-or-later
//
// Known dirty hits rank under known clean ones, each with its reason, and a
// thin snare under a full one.
#include <algorithm>

#include "detect.h"
#include "drum_hits_synth.h"
#include "score.h"

using namespace drum_hits_synth;
using namespace sonora::analyze::drumkit_extract;
using sonora::drumkit::Drum;
using sonora::drumkit::ReasonCode;

namespace {

bool says(const Score& s, ReasonCode code) {
    return std::any_of(s.reasons.begin(), s.reasons.end(), [&](const auto& r) { return r.code == code; });
}

}  // namespace

int main() {
    // 0 clean, 1 clipped, 2 cymbal in the tail, 3 next hit after 68 ms, 4 guitar under it.
    Audio mix, stem;
    mix.rate = stem.rate = 48000;
    mix.channels = stem.channels = 1;
    stem.interleaved.assign(at_s(6.0), 0.0f);
    for (int i = 0; i < 5; ++i) add_snare(stem.interleaved, at_s(0.5 + i), 0.5);
    add_snare(stem.interleaved, at_s(3.568), 0.5);
    for (std::size_t i = at_s(1.5); i < at_s(1.6); ++i)
        stem.interleaved[i] = std::clamp(stem.interleaved[i] * 4.0f, -0.9f, 0.9f);
    Noise noise{11};
    double last = 0.0;
    for (std::size_t i = at_s(2.56); i < at_s(2.8); ++i) {
        const double v = noise();
        stem.interleaved[i] += static_cast<float>(0.2 * (v - last));
        last = v;
    }
    mix.interleaved = stem.interleaved;
    std::vector<float> guitar(at_s(1.0), 0.0f);
    add_backing(guitar, 0.5);
    for (std::size_t i = 0; i < at_s(0.3); ++i) mix.interleaved[at_s(4.5) + i] += guitar[i];
    std::string error;
    check(finish_audio(stem, error) && finish_audio(mix, error), "audio");

    std::vector<Measured> measured;
    for (int i = 0; i < 5; ++i) {
        Found f;
        f.drum = Drum::Snare;
        f.onset = at_s(0.5 + i);
        f.prev = f.onset;
        f.next = i == 3 ? f.onset + at_s(0.068) : f.onset + at_s(1.0);
        measured.push_back(measure_hit_cleanliness(stem, &mix, f));
    }
    const auto s = score_hits(measured, Drum::Snare, false);
    for (int i = 0; i < 5; ++i) std::printf("hit %d score %.0f\n", i, s[std::size_t(i)].score);
    for (int i = 1; i < 5; ++i) check(s[std::size_t(i)].score < s[0].score, "a dirty hit ranks under the clean one");
    check(says(s[1], ReasonCode::Clipped), "clipped is said");
    check(says(s[2], ReasonCode::CymbalTail), "cymbal is said");
    check(says(s[3], ReasonCode::NextHit), "the next hit is said");
    check(says(s[4], ReasonCode::OtherInstruments), "other instruments are said");
    check(s[0].verdict == sonora::drumkit::Verdict::Good, "the clean hit is Good");
    const auto from_mix = score_hits(measured, Drum::Snare, true);
    check(from_mix[0].verdict != sonora::drumkit::Verdict::Good && says(from_mix[0], ReasonCode::NoSeparator),
          "cut from a mix is never Good, and says why");

    std::vector<Measured> three(3, measured[0]);
    three[2].punch_db -= 8.0f;
    three[2].body_db -= 8.0f;
    const auto thin = score_hits(three, Drum::Snare, false);
    check(thin[2].score <= thin[0].score - 20.0f, "a snare without punch and body ranks under a full one");
    return failures == 0 ? 0 : 1;
}
