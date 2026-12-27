// SPDX-License-Identifier: GPL-3.0-or-later
//
// The delay's echoes as the editor draws them (ADR-0272, slice D): for an
// impulse, the level of the dry signal at time 0 and of each repeat at its
// time, in dB relative to the input, left in curve 0 and right in curve 1.
// A bin with no echo is at kDecayFloorDb. The repeat k of a plain stereo
// delay is mix * feedback^(k - 1) at k times the channel's delay; in
// ping-pong the repeats alternate and each crosses once, so left repeat n
// sits at n T_L + (n - 1) T_R with feedback^(2 (n - 1)), right repeat n at
// n (T_L + T_R) with feedback^(2 n - 1).
//
// What the graph does not show: the high-pass and low-pass in the feedback
// loop (they shape each repeat's tone, not its level at the passband), nor
// what the Tape character takes from the treble and the peaks.
// With tempo sync on, the times follow the host's tempo when the snapshot
// carries it (ParamSnapshot::host_tempo_bpm) and the Tempo parameter when
// not, as the processor does. A pure function of a copy of the parameter
// values and the tempo.
#include <algorithm>
#include <cmath>

#include "sonora/native/delay.h"
#include "sonora/native/mix_law.h"

namespace sonora::native {

namespace {

using namespace delay;

// Never more repeats than this, whatever the times: a 1 ms delay at the
// 4 s span is 4000, and a bound keeps the call's cost fixed.
constexpr std::uint32_t kMaxRepeats = 4096;

double seconds_of(const ParamSnapshot& p, bool right) noexcept {
    const bool use_right = right && p.get(kLink, 0.0f) < 0.5f;
    if (p.get(kSync, 1.0f) >= 0.5f) {
        // The host's tempo when it gave one, else the parameter: what
        // process() does (delay.cpp target()).
        const double host = p.host_tempo_bpm;
        const double bpm = std::fmax(kMinTempoBpm, host > 0.0 && std::isfinite(host) ? host : double(p.get(kTempo, 120.0f)));
        const long idx = std::lround(p.get(use_right ? kNoteR : kNoteL, 11.0f));
        const std::uint32_t i = idx < 0 ? 0u : (static_cast<std::uint32_t>(idx) >= kNoteCount ? kNoteCount - 1 : static_cast<std::uint32_t>(idx));
        return kNoteBeats[i] * 60.0 / bpm;
    }
    return std::fmax(1e-3, p.get(use_right ? kTimeR : kTimeL, 375.0f) * 1e-3);
}

// Puts a level at `t` seconds into its bin, keeping the louder of two.
void put(float* db, std::uint32_t n, double t, double level_db) noexcept {
    if (!(t >= 0.0) || t > kDecaySeconds) return;
    const auto i = static_cast<std::uint32_t>(std::lround(t / kDecaySeconds * double(n - 1)));
    if (i < n && level_db > db[i]) db[i] = static_cast<float>(std::fmax(level_db, double(kDecayFloorDb)));
}

class DelayResponse final : public ResponseModel {
public:
    ResponseKind kind() const noexcept override { return ResponseKind::Decay; }
    bool follows_host_tempo() const noexcept override { return true; }

    void decay(const ParamSnapshot& p, int channel, float* db, std::uint32_t n) const noexcept override {
        for (std::uint32_t i = 0; i < n; ++i) db[i] = kDecayFloorDb;
        if (n < 2) return;
        const double mix = std::clamp(0.01 * p.get(kMix, 30.0f), 0.0, 1.0);
        const double fb = std::clamp(0.01 * p.get(kFeedback, 35.0f), 0.0, 0.99);
        const bool right = channel == 1;
        const double tl = seconds_of(p, false), tr = seconds_of(p, true);
        auto level = [&](double power) { return 20.0 * std::log10(std::fmax(1e-9, mix * std::pow(fb, power))); };
        put(db, n, 0.0, 20.0 * std::log10(std::fmax(1e-9, p.get(kCharacter, 0.0f) >= 0.5f ? dry_at_unity(mix) : 1.0 - mix)));
        const bool ping = p.get(kPingPong, 0.0f) >= 0.5f;
        for (std::uint32_t k = 1; k <= kMaxRepeats; ++k) {
            const double lvl_a = ping ? level(right ? 2.0 * k - 1.0 : 2.0 * (k - 1.0)) : level(k - 1.0);
            const double t = ping ? (right ? k * (tl + tr) : k * tl + (k - 1.0) * tr) : k * (right ? tr : tl);
            if (t > kDecaySeconds || lvl_a < kDecayFloorDb - 1.0) break;
            put(db, n, t, lvl_a);
        }
    }
};

const DelayResponse kModel;

}  // namespace

const ResponseModel* delay_response() noexcept { return &kModel; }

}  // namespace sonora::native
