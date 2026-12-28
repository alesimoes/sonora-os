// SPDX-License-Identifier: GPL-3.0-or-later
//
// CabStage (cab_stage.h) against AS Cab with the same choices (ADR-0417
// section 9): the cabinet behind a head must be the cabinet on its own.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <new>
#include <vector>

#include "cab_stage.h"
#include "sonora/native/cab.h"

namespace {
// Counted so that "the same setup keeps the response" can be seen: computing
// one allocates.
std::size_t allocations = 0;
}  // namespace

void* operator new(std::size_t n) {
    ++allocations;
    if (void* p = std::malloc(n != 0 ? n : 1)) return p;
    throw std::bad_alloc();
}
void operator delete(void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }

namespace {

using namespace sonora::native;

int failures = 0;
#define CHECK(c)                                                          \
    do {                                                                  \
        if (!(c)) {                                                       \
            std::fprintf(stderr, "FAIL %s:%d %s\n", __FILE__, __LINE__, #c); \
            ++failures;                                                   \
        }                                                                 \
    } while (0)

constexpr std::uint32_t kFrames = 9000;
// Not a multiple of the partition, so blocks of the two cross its boundaries.
constexpr std::uint32_t kBlock = 113;

using Stereo = std::vector<std::vector<float>>;

Stereo noise() {
    Stereo x(2, std::vector<float>(kFrames));
    std::uint32_t s = 1;
    for (auto& ch : x) {
        for (float& v : ch) {
            s = s * 1664525u + 1013904223u;
            v = 0.5f * (static_cast<float>(s >> 8) / 8388608.0f - 1.0f);
        }
    }
    return x;
}

Stereo through_stage(cab::CabStage& stage, Stereo x) {
    for (std::uint32_t at = 0; at < kFrames; at += kBlock) {
        float* io[2] = {x[0].data() + at, x[1].data() + at};
        stage.process(io, std::min(kBlock, kFrames - at));
    }
    return x;
}

Stereo through_cab(const cab::CabSetup& s, double rate, const Stereo& x) {
    const auto p = make_cab_builtin();
    p->set_param(cab::kCabinet, static_cast<float>(s.cabinet));
    p->set_param(cab::kSpeaker, static_cast<float>(s.speaker));
    p->set_param(cab::kMic, static_cast<float>(s.mic));
    p->set_param(cab::kPosition, static_cast<float>(s.position));
    p->set_param(cab::kDistance, static_cast<float>(s.distance_cm));
    Stereo y(2, std::vector<float>(kFrames));
    CHECK(p->prepare(rate, kBlock, 2));
    for (std::uint32_t at = 0; at < kFrames; at += kBlock) {
        const float* in[2] = {x[0].data() + at, x[1].data() + at};
        float* out[2] = {y[0].data() + at, y[1].data() + at};
        const AudioBuffers io{in, out, nullptr, 2, 0, std::min(kBlock, kFrames - at)};
        p->process(io, nullptr, 0, Transport{});
    }
    return y;
}

double difference(const Stereo& a, const Stereo& b) {
    double worst = 0.0;
    for (std::size_t c = 0; c < a.size(); ++c) {
        for (std::size_t i = 0; i < a[c].size(); ++i) {
            worst = std::max(worst, static_cast<double>(std::fabs(a[c][i] - b[c][i])));
        }
    }
    return worst;
}

void matches_the_cab() {
    cab::CabSetup other;
    other.cabinet = sonora::cabinets::kFirstShape + 3;
    other.speaker = 2;
    other.mic = 3;
    other.position = 3;
    other.distance_cm = 12.0;
    const Stereo x = noise();
    for (const cab::CabSetup& s : {cab::CabSetup{}, other}) {
        for (const double rate : {44100.0, 48000.0, 96000.0}) {
            cab::CabStage stage;
            CHECK(stage.prepare(s, rate, 2));
            const Stereo y = through_stage(stage, x);
            const double d = difference(y, through_cab(s, rate, x));
            std::printf("cabinet %u at %.0f Hz: worst difference %.2g\n", s.cabinet, rate, d);
            CHECK(d <= 1e-6);
            CHECK(difference(y, x) > 1e-3);  // and it did something
        }
    }
}

void same_setup_keeps_the_response() {
    const Stereo x = noise();
    cab::CabStage stage;
    CHECK(stage.prepare({}, 48000.0, 2));
    const Stereo first = through_stage(stage, x);
    const std::size_t before = allocations;
    CHECK(stage.prepare({}, 48000.0, 2));
    CHECK(allocations == before);
    // Reset: nothing of the last pass is left in the convolvers.
    CHECK(difference(through_stage(stage, x), first) == 0.0);
    cab::CabSetup far;
    far.distance_cm = 20.0;
    CHECK(stage.prepare(far, 48000.0, 2));
    CHECK(allocations != before);
    CHECK(difference(through_stage(stage, x), first) > 1e-4);
}

void refuses_with_a_reason() {
    cab::CabStage stage;
    cab::CabSetup none;
    none.cabinet = 1;  // one of the older voicings: no parts
    CHECK(!stage.prepare(none, 48000.0, 2));
    CHECK(stage.error()[0] != '\0');
    CHECK(!stage.prepare({}, 48000.0, 3));
    CHECK(!stage.prepare({}, 0.0, 2));
}

}  // namespace

int main() {
    matches_the_cab();
    same_setup_keeps_the_response();
    refuses_with_a_reason();
    return failures == 0 ? 0 : 1;
}
