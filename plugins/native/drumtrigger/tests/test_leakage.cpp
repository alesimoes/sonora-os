// SPDX-License-Identifier: GPL-3.0-or-later
//
// ADR-0400 section 4: how much of the attack the leakage test has to hear.
// Every drum of a kit against every other one arriving through its microphone,
// judged on the first 5, 10 and 15 ms, at the default Reject. The pairs the
// shape can tell apart are held at the length the plugin uses; the others are
// printed, because Veto from the other microphone is their answer.
#include "leakage.h"
#include "support.h"

using namespace dttest;
using sonora::native::dt::SampleShape;
using sonora::native::dt::Shape3;
using sonora::native::dt::too_unlike;
using sonora::native::dt::unlikeness;

namespace {

constexpr double kFs = 48000.0;
constexpr float kReject = 50.0f;
constexpr int kTakes = 40;
constexpr double kLongest = 0.015;

struct Voice {
    const char* name;
    Signal (*make)(int take);
};

// No two strokes of a drum are the same: pitch, ring and beater move by up to
// a tenth either way, and the room adds noise 40 dB down.
double spread(int take, int salt) { return 1.0 + 0.1 * std::sin(1.7 * take + 2.3 * salt); }

Signal in_the_room(Signal x, int take) {
    const Signal room = snare(kFs, 0.004f, static_cast<std::uint32_t>(900 + take));
    add(x, room, 0);
    return x;
}
Signal kick_take(int t) { return in_the_room(kick(kFs, 0.2, 0.05 * spread(t, 1)), t); }
Signal snare_take(int t) { return in_the_room(snare(kFs, 0.4f, static_cast<std::uint32_t>(t + 1)), t); }
Signal high_take(int t) { return in_the_room(tom(kFs, 180.0 * spread(t, 2)), t); }
Signal mid_take(int t) { return in_the_room(tom(kFs, 130.0 * spread(t, 3)), t); }
Signal floor_take(int t) { return in_the_room(tom(kFs, 85.0 * spread(t, 4)), t); }

const Voice kVoices[] = {
    {"kick", kick_take}, {"snare", snare_take}, {"high tom", high_take}, {"mid tom", mid_take}, {"floor tom", floor_take}};
constexpr int kCount = 5;

Shape3 shape_of(const Signal& x, double ms) {
    SampleShape s;
    s.build(x.data(), x.size(), kFs, kLongest);
    return s.window(static_cast<std::size_t>(ms * 1e-3 * kFs));
}

// Strokes of `heard` that would play `kit`'s sample, of kTakes.
int plays(const Voice& kit, const Voice& heard, double ms) {
    const Shape3 ref = shape_of(kit.make(1000), ms);
    int n = 0;
    for (int t = 0; t < kTakes; ++t) {
        n += too_unlike(unlikeness(shape_of(heard.make(t), ms), ref, kFs), kReject) ? 0 : 1;
    }
    return n;
}

}  // namespace

int main() {
    for (double ms : {5.0, 10.0, 15.0}) {
        std::printf("\n%.0f ms of attack, Reject %.0f %%: strokes of the drum across that play the kit's drum down, of %d\n",
                    ms, static_cast<double>(kReject), kTakes);
        for (int k = 0; k < kCount; ++k) {
            std::printf("%-10s", kVoices[k].name);
            for (int h = 0; h < kCount; ++h) {
                const int n = plays(kVoices[k], kVoices[h], ms);
                std::printf(" %4d", n);
                if (h == k) CHECK(n == kTakes);  // its own strokes are never refused
                // Kick and snare, both ways, at every length the plugin may judge on.
                if (k < 2 && h < 2 && h != k) CHECK(n == 0);
            }
            std::printf("\n");
        }
    }
    std::printf("native_drumtrigger_leakage: ok\n");
    return 0;
}
