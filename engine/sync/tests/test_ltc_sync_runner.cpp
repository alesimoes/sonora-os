// SPDX-License-Identifier: GPL-3.0-or-later
// LTC sync end to end without a device (ADR-0124, amendment of 2026-11-15):
// synthetic LTC at each of the four rates goes in through the channel tap
// as a backend's periods would deliver it, the runner decodes it on its
// ticks, locks, locates and plays a scripted transport, and reports what
// the Sync window shows; silence then gives free-wheel, no signal and a
// stop. Generate writes LTC on the chosen output that decodes back to the
// playhead's timecode. Refusals keep the settings. No clock, no sleep: a
// tick is every second period, 10 ms of samples.
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include "ltc_test_helpers.h"
#include "sonora/sync/ltc_channel_tap.h"
#include "sonora/sync/ltc_sync_runner.h"

using namespace ltc_test;
using sonora::backend::AudioBlock;
using sonora::sync::LtcChannelTap;
using sonora::sync::LtcSessionTimecode;
using sonora::sync::LtcSyncFormat;
using sonora::sync::LtcSyncRunner;

namespace {

constexpr std::uint32_t kPeriod = 240;  // 5 ms at 48 kHz
constexpr std::uint32_t kInputs = 4;
constexpr std::uint32_t kOutputs = 6;
constexpr std::int64_t kOrigin = 3600LL * kSr;  // 01:00:00:00 at session frame 0

const api::LtcSyncRate kRates[] = {api::LtcSyncRate::Fps24, api::LtcSyncRate::Fps25,
                                   api::LtcSyncRate::Fps2997Drop, api::LtcSyncRate::Fps30};

LtcRate codec(api::LtcSyncRate r) { return static_cast<LtcRate>(r); }

LtcSessionTimecode session_at(api::LtcSyncRate rate) {
    LtcSessionTimecode t;
    t.rate = rate;
    t.rate_name = api::ltc_rate_text(rate);
    t.origin = kOrigin;
    return t;
}

api::LtcSyncSettings chase_on(api::LtcSyncRate rate, std::uint32_t input) {
    api::LtcSyncSettings s;
    s.mode = api::LtcSyncMode::Chase;
    s.rate = rate;
    s.input = input;
    return s;
}

api::LtcSyncSettings generate_on(api::LtcSyncRate rate, std::uint32_t output) {
    api::LtcSyncSettings s;
    s.mode = api::LtcSyncMode::Generate;
    s.rate = rate;
    s.output = output;
    return s;
}

// The engine's half the test plays: periods through the tap, and a transport
// that does what the runner's commands ask.
struct Rig {
    ScriptedEngine engine;
    LtcChannelTap tap{1u << 16, kSr / 20};
    LtcSyncRunner runner{engine, tap, LtcSyncFormat{kSr, kInputs, kOutputs}};
    std::vector<std::vector<float>> in =
        std::vector<std::vector<float>>(kInputs, std::vector<float>(kPeriod));
    std::vector<std::vector<float>> out =
        std::vector<std::vector<float>>(kOutputs, std::vector<float>(kPeriod));
    std::vector<const float*> in_ptr;
    std::vector<float*> out_ptr;
    TransportState state = TransportState::Stopped;
    std::uint64_t playhead = 0;
    std::size_t handled = 0;
    std::uint32_t periods = 0;
    // False: the control thread is stalled; periods go on, ticks do not.
    bool ticking = true;

    Rig() {
        for (auto& c : in) in_ptr.push_back(c.data());
        for (auto& c : out) out_ptr.push_back(c.data());
    }

    void obey() {
        for (; handled < engine.commands.size(); ++handled) {
            const api::CommandRequest& c = engine.commands[handled];
            if (c.command == "transport.locate") playhead = std::strtoull(c.argument.c_str(), nullptr, 10);
            if (c.command == "transport.play") state = TransportState::Rolling;
            if (c.command == "transport.stop") state = TransportState::Stopped;
        }
        engine.set(state, playhead);
    }

    // One period: `signal` (kPeriod samples, or none for silence) on in_<n>.
    void period(const float* signal, std::uint32_t channel) {
        for (std::uint32_t c = 0; c < kInputs; ++c) {
            for (std::uint32_t i = 0; i < kPeriod; ++i) {
                in[c][i] = (c + 1 == channel && signal != nullptr) ? signal[i] : 0.0f;
            }
        }
        const AudioBlock b{in_ptr.data(), kInputs, out_ptr.data(), kOutputs, kPeriod, 0, 0};
        tap.process(b);
        if (state != TransportState::Stopped) playhead += kPeriod;
        if (++periods % 2 == 0 && ticking) {
            engine.set(state, playhead);
            runner.tick();
            obey();
        }
    }
};

void chase_locks_at(api::LtcSyncRate rate) {
    Rig rig;
    std::string why;
    CHECK(rig.runner.configure(chase_on(rate, 3), session_at(rate), why));
    CHECK(why.empty());
    CHECK(rig.runner.status() == api::LtcSyncStatus::NoSignal);
    CHECK(rig.tap.input() == 2);

    // Two seconds of 01:00:10:00 onwards on in_3.
    LtcEncoder enc(kSr, codec(rate));
    LtcTime next = tc(1, 0, 10, 0, codec(rate));
    std::vector<float> chunk(kPeriod);
    api::LtcSyncStatus seen = api::LtcSyncStatus::NoSignal;
    for (std::uint32_t p = 0; p < 2 * kSr / kPeriod; ++p) {
        next = enc.render(next, Span<float>{chunk.data(), chunk.size()});
        rig.period(chunk.data(), 3);
        if (rig.runner.status() == api::LtcSyncStatus::Locked) seen = api::LtcSyncStatus::Locked;
    }
    CHECK(seen == api::LtcSyncStatus::Locked);
    CHECK(rig.runner.status() == api::LtcSyncStatus::Locked);
    CHECK(rig.runner.settings() == chase_on(rate, 3));
    // The readout is the timecode just heard: 01:00:11:xx after two seconds.
    CHECK(rig.runner.has_time());
    CHECK(rig.runner.time().h == 1 && rig.runner.time().m == 0);
    CHECK(rig.runner.time().s == 11 || rig.runner.time().s == 12);
    // Located into the session at timecode - origin (ten seconds in), then
    // played, and the playhead follows within the chase window.
    CHECK(rig.engine.count("transport.locate") >= 1);
    CHECK(rig.engine.count("transport.play") == 1);
    CHECK(rig.state == TransportState::Rolling);
    const std::uint64_t heard = LtcTime{rig.runner.time().h, rig.runner.time().m,
                                        rig.runner.time().s, rig.runner.time().frame, codec(rate)}
                                    .to_samples(kSr);
    const std::uint64_t want = heard - static_cast<std::uint64_t>(kOrigin);
    const std::uint64_t gap = rig.playhead > want ? rig.playhead - want : want - rig.playhead;
    CHECK(gap <= 3u * kSr / 24u);

    // The cable is pulled: free-wheel through a short gap, then no signal,
    // and the transport stops.
    bool free_wheel = false;
    for (std::uint32_t p = 0; p < 2 * LtcSyncRunner::kSilenceTicks + 4; ++p) {
        rig.period(nullptr, 3);
        if (rig.runner.status() == api::LtcSyncStatus::FreeWheel) free_wheel = true;
    }
    CHECK(free_wheel);
    CHECK(rig.runner.status() == api::LtcSyncStatus::NoSignal);
    CHECK(rig.engine.count("transport.stop") == 1);
    CHECK(rig.state == TransportState::Stopped);
    if (failures != 0) std::fprintf(stderr, "  at rate %s\n", api::ltc_rate_text(rate));
}

void another_channel_is_not_chased() {
    Rig rig;
    std::string why;
    CHECK(rig.runner.configure(chase_on(api::LtcSyncRate::Fps25, 1), session_at(api::LtcSyncRate::Fps25), why));
    LtcEncoder enc(kSr, LtcRate::Fps25);
    LtcTime next = tc(1, 0, 10, 0);
    std::vector<float> chunk(kPeriod);
    for (std::uint32_t p = 0; p < kSr / kPeriod; ++p) {
        next = enc.render(next, Span<float>{chunk.data(), chunk.size()});
        rig.period(chunk.data(), 2);
    }
    CHECK(rig.runner.status() == api::LtcSyncStatus::NoSignal);
    CHECK(!rig.runner.has_time());
    CHECK(rig.engine.commands.empty());
}

void refusals_keep_the_settings() {
    Rig rig;
    std::string why;
    const api::LtcSyncSettings good = chase_on(api::LtcSyncRate::Fps25, 2);
    CHECK(rig.runner.configure(good, session_at(api::LtcSyncRate::Fps25), why));

    why.clear();
    CHECK(!rig.runner.configure(chase_on(api::LtcSyncRate::Fps30, 2), session_at(api::LtcSyncRate::Fps25), why));
    CHECK(why.find("session's timecode runs at 25") != std::string::npos);
    why.clear();
    CHECK(!rig.runner.configure(chase_on(api::LtcSyncRate::Fps25, kInputs + 1), session_at(api::LtcSyncRate::Fps25), why));
    CHECK(why.find("no in_5") != std::string::npos);
    why.clear();
    CHECK(!rig.runner.configure(generate_on(api::LtcSyncRate::Fps25, 2), session_at(api::LtcSyncRate::Fps25), why));
    CHECK(why.find("monitor mix") != std::string::npos);
    why.clear();
    LtcSessionTimecode film = session_at(api::LtcSyncRate::Fps24);
    film.has_ltc_rate = false;
    film.rate_name = "23.976";
    CHECK(!rig.runner.configure(chase_on(api::LtcSyncRate::Fps24, 2), film, why));
    CHECK(why.find("23.976") != std::string::npos);

    CHECK(rig.runner.settings() == good);
    CHECK(rig.tap.input() == 1);

    // Off releases both channels.
    CHECK(rig.runner.configure(api::LtcSyncSettings{}, session_at(api::LtcSyncRate::Fps25), why));
    CHECK(rig.runner.status() == api::LtcSyncStatus::Off);
    CHECK(rig.tap.input() == LtcChannelTap::kNone && rig.tap.output() == LtcChannelTap::kNone);
}

void a_session_of_another_rate_stops_the_sync() {
    Rig rig;
    std::string why;
    CHECK(rig.runner.configure(chase_on(api::LtcSyncRate::Fps25, 2), session_at(api::LtcSyncRate::Fps25), why));
    // Same rate: a fresh chase, still on.
    CHECK(rig.runner.session_opened(session_at(api::LtcSyncRate::Fps25), why));
    CHECK(rig.runner.active() && rig.runner.status() == api::LtcSyncStatus::NoSignal);
    CHECK(!rig.runner.session_opened(session_at(api::LtcSyncRate::Fps30), why));
    CHECK(why.find("session's timecode runs at 30") != std::string::npos);
    CHECK(!rig.runner.active());
    CHECK(rig.tap.input() == LtcChannelTap::kNone);
}

void generate_reads_back_at(api::LtcSyncRate rate) {
    const int before = failures;
    Rig rig;
    std::string why;
    CHECK(rig.runner.configure(generate_on(rate, 4), session_at(rate), why));
    CHECK(rig.runner.status() == api::LtcSyncStatus::Idle);
    CHECK(rig.tap.output() == 3);
    // Stopped: nothing goes out.
    for (int p = 0; p < 20; ++p) rig.period(nullptr, 0);
    bool silent = true;
    for (float s : rig.out[3]) silent = silent && s == 0.0f;
    CHECK(silent);

    // Rolling from twenty seconds in: 01:00:20:00 at the playhead.
    rig.playhead = 20u * kSr;
    rig.state = TransportState::Rolling;
    rig.engine.set(rig.state, rig.playhead);
    LtcDecoder dec(kSr, codec(rate));
    LtcDecoded decoded;
    std::size_t good = 0;
    std::int64_t worst = 0;
    for (std::uint32_t p = 0; p < 2 * kSr / kPeriod; ++p) {
        const std::uint64_t at = rig.playhead;  // the session frame this period plays
        rig.period(nullptr, 0);
        dec.feed(Span<const float>{rig.out[3].data(), kPeriod}, decoded);
        for (std::size_t i = 0; i < decoded.count; ++i) {
            ++good;
            // The frame just heard ended here; it started a frame earlier.
            const std::int64_t end = static_cast<std::int64_t>(at + decoded.end_offset[i]) + kOrigin;
            const std::int64_t start = static_cast<std::int64_t>(decoded.time[i].to_samples(kSr));
            const RateRatio r = rate_ratio(codec(rate));
            const std::int64_t frame = static_cast<std::int64_t>(kSr * r.den / r.num);
            const std::int64_t off = end - frame - start;
            if ((off < 0 ? -off : off) > (worst < 0 ? -worst : worst)) worst = off;
        }
    }
    CHECK(rig.runner.status() == api::LtcSyncStatus::Generating);
    CHECK(good >= 30);
    // Within a frame of the playhead's own timecode (the cushion is led by
    // the generator; the rest is the decoder's sync-word latency).
    const RateRatio r = rate_ratio(codec(rate));
    CHECK((worst < 0 ? -worst : worst) <= static_cast<std::int64_t>(kSr * r.den / r.num));
    if (failures != before) {
        std::fprintf(stderr, "  generate at rate %s: %zu frames, worst offset %lld samples\n",
                     api::ltc_rate_text(rate), good, static_cast<long long>(worst));
    }
}

// Review of #855: a control-thread stall longer than the output cushion
// (but short of the generator's jump limit) ran the ring dry, the callback
// played silence, then the generator wrote the whole stalled interval and
// the callback played it late: the LTC out lagged the session by the stall
// from then on. After the stall the read-back timecode must sit where it
// sat before, within one tick.
void generate_survives_a_stall() {
    Rig rig;
    std::string why;
    CHECK(rig.runner.configure(generate_on(api::LtcSyncRate::Fps25, 4), session_at(api::LtcSyncRate::Fps25), why));
    rig.playhead = 20u * kSr;
    rig.state = TransportState::Rolling;
    rig.engine.set(rig.state, rig.playhead);
    LtcDecoder dec(kSr, LtcRate::Fps25);
    LtcDecoded decoded;
    constexpr std::int64_t kFrame = kSr / 25;
    constexpr std::uint32_t kTick = 2 * kPeriod;
    // The offset of each frame heard: where the session stood when it ended,
    // less where its label says it ended.
    const auto run = [&](std::uint32_t periods, std::vector<std::int64_t>& offsets) {
        for (std::uint32_t p = 0; p < periods; ++p) {
            const std::uint64_t at = rig.playhead;
            rig.period(nullptr, 0);
            dec.feed(Span<const float>{rig.out[3].data(), kPeriod}, decoded);
            for (std::size_t i = 0; i < decoded.count; ++i) {
                const std::int64_t end = static_cast<std::int64_t>(at + decoded.end_offset[i]) + kOrigin;
                offsets.push_back(end - kFrame - static_cast<std::int64_t>(decoded.time[i].to_samples(kSr)));
            }
        }
    };
    std::vector<std::int64_t> before, settling, after;
    run(kSr / kPeriod, before);          // one second
    rig.ticking = false;                 // a 120 ms stall: past the 50 ms cushion
    std::vector<std::int64_t> during;
    run(120u * kSr / 1000u / kPeriod, during);
    rig.ticking = true;
    run(kSr / 2 / kPeriod, settling);    // half a second to re-prime and re-lock
    run(kSr / kPeriod, after);           // one more second, measured
    CHECK(before.size() >= 10 && after.size() >= 10);
    if (before.empty() || after.empty()) return;
    const std::int64_t ref = before.back();
    std::int64_t worst = 0;
    for (std::int64_t off : after) {
        const std::int64_t d = off > ref ? off - ref : ref - off;
        if (d > worst) worst = d;
    }
    CHECK(worst <= static_cast<std::int64_t>(kTick));
    if (worst > static_cast<std::int64_t>(kTick)) {
        std::fprintf(stderr, "  after a 120 ms stall the LTC out moved %lld samples\n",
                     static_cast<long long>(worst));
    }
}

// The tap's troubles reach the event's flags (api::kLtc*), held for a while
// so a reader sees them: a chased input that is not in the block, and an
// output ring that ran dry while rolling.
void tap_troubles_are_reported() {
    {
        Rig rig;
        std::string why;
        CHECK(rig.runner.configure(chase_on(api::LtcSyncRate::Fps25, 4), session_at(api::LtcSyncRate::Fps25), why));
        // The backend gives three channels: in_4 is absent.
        const AudioBlock b{rig.in_ptr.data(), 3, rig.out_ptr.data(), kOutputs, kPeriod, 0, 0};
        rig.tap.process(b);
        rig.runner.tick();
        CHECK((rig.runner.problems() & api::kLtcInputAbsent) != 0);
        // Present again: the flag goes once its hold runs out.
        for (std::uint32_t p = 0; p < 2 * (LtcSyncRunner::kProblemHoldTicks + 1); ++p) rig.period(nullptr, 4);
        CHECK(rig.runner.problems() == 0);
    }
    {
        Rig rig;
        std::string why;
        CHECK(rig.runner.configure(generate_on(api::LtcSyncRate::Fps25, 4), session_at(api::LtcSyncRate::Fps25), why));
        rig.playhead = 20u * kSr;
        rig.state = TransportState::Rolling;
        rig.engine.set(rig.state, rig.playhead);
        for (std::uint32_t p = 0; p < kSr / kPeriod; ++p) rig.period(nullptr, 0);
        CHECK(rig.runner.problems() == 0);
        rig.ticking = false;
        for (std::uint32_t p = 0; p < 120u * kSr / 1000u / kPeriod; ++p) rig.period(nullptr, 0);
        rig.ticking = true;
        rig.period(nullptr, 0);
        rig.period(nullptr, 0);
        CHECK((rig.runner.problems() & api::kLtcOutputUnderrun) != 0);
    }
}

}  // namespace

int main() {
    for (api::LtcSyncRate rate : kRates) chase_locks_at(rate);
    another_channel_is_not_chased();
    refusals_keep_the_settings();
    a_session_of_another_rate_stops_the_sync();
    for (api::LtcSyncRate rate : kRates) generate_reads_back_at(rate);
    generate_survives_a_stall();
    tap_troubles_are_reported();
    if (failures == 0) std::printf("ltc sync runner: ok\n");
    return failures == 0 ? 0 : 1;
}
