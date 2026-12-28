// SPDX-License-Identifier: GPL-3.0-or-later
//
// Finding kick and snare in a dense synthetic mix, and a double kick (plan
// dsp.drum_trigger §7).
#include <algorithm>

#include "detect.h"
#include "drum_hits_synth.h"

using namespace drum_hits_synth;
using sonora::analyze::drumkit_extract::detect_hits;
using sonora::analyze::drumkit_extract::Found;
using sonora::drumkit::Drum;
using sonora::drumkit::SourceKind;

namespace {

struct Note {
    Drum drum;
    std::size_t at;
};

void dense_mix() {
    std::vector<float> x(at_s(17.0), 0.0f);
    std::vector<Note> notes;
    for (int i = 0; i < 32; ++i) {
        const std::size_t at = at_s(0.5 + 0.5 * i);
        notes.push_back({i % 2 == 0 ? Drum::Kick : Drum::Snare, at});
        if (i % 2 == 0) add_kick(x, at);
        else add_snare(x, at, 0.5, 7u + static_cast<std::uint32_t>(i));
        add_hat(x, at + at_s(0.25), 0.12, 99u + static_cast<std::uint32_t>(i));
    }
    add_backing(x, 0.08);
    const auto found = detect_hits(x, SourceKind::Mix);
    std::size_t recalled = 0, right = 0;
    auto close = [](std::size_t a, std::size_t b) { return (a > b ? a - b : b - a) < at_s(0.025); };
    for (const Note& n : notes)
        recalled += std::any_of(found.begin(), found.end(),
                                [&](const Found& f) { return f.drum == n.drum && close(f.onset, n.at); });
    for (const Found& f : found)
        right += std::any_of(notes.begin(), notes.end(),
                             [&](const Note& n) { return f.drum == n.drum && close(f.onset, n.at); });
    std::printf("dense mix: recall %zu/%zu, precision %zu/%zu\n", recalled, notes.size(), right, found.size());
    check(recalled * 10 >= notes.size() * 9, "recall at least 90 %");
    check(!found.empty() && right * 100 >= found.size() * 95, "class precision at least 95 %");
}

void double_kick() {
    std::vector<float> x(at_s(9.0), 0.0f);
    for (int i = 0; i < 8; ++i) {
        add_kick(x, at_s(0.5 + i));
        add_kick(x, at_s(0.56 + i));
    }
    const auto found = detect_hits(x, SourceKind::Kick);
    std::printf("double kick: %zu of 16\n", found.size());
    check(found.size() == 16, "both strokes of a 60 ms double kick are hits");
    for (const Found& f : found)
        check(f.next - f.onset < at_s(0.12) || (f.onset > f.prev && f.onset - f.prev < at_s(0.12)),
              "each stroke knows its neighbour is close");
}

}  // namespace

int main() {
    dense_mix();
    double_kick();
    return failures == 0 ? 0 : 1;
}
