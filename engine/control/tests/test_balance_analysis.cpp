// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Reference view's control half (ADR-0419): the analyser's averages from
// a fed ring (level, one gate for every slot, a break, a table change, a
// reset), its thread, the commands, when a message is due and what state it
// says, a session change, and one message through the server.
#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "sonora/api/balance_analysis.h"
#include "sonora/balance_analyser.h"
#include "sonora/balance_commands.h"
#include "sonora/balance_tap.h"
#include "sonora/command.h"
#include "sonora/engine_control_in_process.h"
#include "sonora/session.h"
#include "sonora/transport.h"

namespace {

using namespace sonora;
using spectral_match::kCurveFft;
using spectral_match::kCurveHop;

int failures = 0;

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++failures;                                                          \
        }                                                                        \
    } while (0)

constexpr uint32_t kRate = 48000;
constexpr uint32_t kBlock = 256;

// The audio thread's half, on the test's: a 1 kHz sine on each slot's left.
struct Feeder {
    explicit Feeder(BalanceTap& t) : tap(t) {}

    void block(float master, float track0 = 0.0f) {
        ++stamp;
        tap.begin_block(true);
        strip(TapSource::Master, 0, master);
        strip(TapSource::Track, 0, track0);
        tap.end_mix(kBlock, stamp);
        at += kBlock;
    }
    void frames(uint32_t n, float master, float track0 = 0.0f) {
        for (uint32_t done = 0; done < n; done += kBlock) block(master, track0);
    }

    BalanceTap& tap;
    uint64_t stamp = 0;
    uint64_t at = 0;

private:
    void strip(TapSource kind, uint32_t index, float amplitude) {
        std::vector<float> l(kBlock), r(kBlock, 0.0f);
        for (uint32_t i = 0; i < kBlock; ++i) {
            // Whole cycles in 48 samples, so the phase never drifts.
            l[i] = amplitude * float(std::sin(2.0 * 3.14159265358979 * double((at + i) % 48) / 48.0));
        }
        const float* const lr[2] = {l.data(), r.data()};
        tap.feed(kind, index, lr, kBlock, stamp);
    }
};

std::size_t point_of(double hz) {
    std::size_t p = 0;
    while (p + 1 < spectral_match::kCurvePoints && spectral_match::curve_hz(p + 1) <= hz) ++p;
    return p;
}

void analyser_measures_the_master() {
    BalanceTap tap;
    tap.prepare(kRate, kBlock, 2, 1);
    tap.set_enabled(true);
    BalanceAnalyser analyser(tap, kRate);
    CHECK(analyser.usable());
    Feeder feed(tap);
    CHECK(analyser.averages().windows == 0 && analyser.averages().power.size() == 1);

    feed.frames(kCurveFft + 2 * kCurveHop, 0.5f);
    analyser.drain();
    BalanceAnalyser::Averages a = analyser.averages();
    CHECK(a.windows == 3 && a.dropped == 0 && a.table == 0);
    const double db = 10.0 * std::log10(a.power[0][point_of(1000.0)]);
    CHECK(std::fabs(db - 10.0 * std::log10(0.125)) < 0.1);
    CHECK(a.power[0][point_of(100.0)] < 1e-6);

    const uint32_t before = a.generation;
    analyser.reset();
    a = analyser.averages();
    CHECK(a.generation != before && a.windows == 0 && a.power[0][point_of(1000.0)] == 0.0);

    // A stop drops the window begun: what follows is another passage.
    feed.frames(kCurveFft - kBlock, 0.5f);
    tap.begin_block(false);
    feed.frames(kCurveFft - kBlock, 0.5f);
    analyser.drain();
    CHECK(analyser.averages().windows == 0);
    feed.block(0.5f);
    analyser.drain();
    CHECK(analyser.averages().windows == 1);
}

void sources_share_the_masters_windows() {
    BalanceTap tap;
    tap.prepare(kRate, kBlock, 2, 1);
    tap.set_enabled(true);
    BalanceAnalyser analyser(tap, kRate);
    Feeder feed(tap);
    feed.frames(kCurveFft, 0.5f);
    const BalanceStrip strips[1] = {{TapSource::Track, 0}};
    CHECK(tap.post(strips, 1, 5));
    analyser.drain();
    const uint32_t before = analyser.averages().generation;
    CHECK(analyser.averages().windows == 1);

    // Another list of sources: the averages start again, gated before the
    // Master's chain. A Master that sounds with silent sources (its reverb's
    // tail) counts for nobody.
    feed.frames(kCurveFft, 0.5f, 0.0f);
    analyser.drain();
    BalanceAnalyser::Averages a = analyser.averages();
    CHECK(a.generation != before && a.table == 5 && a.power.size() == 2 && a.windows == 0);

    feed.frames(2 * kCurveFft, 0.5f, 0.25f);
    analyser.drain();
    a = analyser.averages();
    const std::size_t p = point_of(1000.0);
    CHECK(a.windows >= 3 && a.power[0][p] > 0.0 && a.power[1][p] > 0.0 && a.power[1][p] < a.power[0][p]);
}

void a_full_ring_is_counted() {
    BalanceTap tap;
    tap.prepare(1000, kBlock, 2, 1);   // a small ring
    tap.set_enabled(true);
    BalanceAnalyser analyser(tap, kRate);
    Feeder feed(tap);
    while (tap.dropped() < 3 && feed.stamp < 100000) feed.block(0.5f);
    analyser.drain();
    CHECK(analyser.averages().dropped == 3);
    analyser.reset();
    CHECK(analyser.averages().dropped == 0);
}

void a_rate_the_grid_does_not_fit() {
    BalanceTap tap;
    tap.prepare(22050, kBlock, 2, 1);
    const Transport transport(22050);
    BalanceService service(tap, transport, 22050);
    std::string why;
    CHECK(!service.set_enabled(true, why) && !why.empty());
    CHECK(!service.enabled() && !tap.enabled());
}

model::Snapshot doc(const std::string& session, bool solo, bool gone = false) {
    auto edit = std::make_shared<model::EditState>();
    if (!gone) {
        auto t = std::make_shared<model::TrackEdit>();
        t->id = 11;
        edit->tracks.push_back(t);
    }
    model::Snapshot s;
    s.edit = edit;
    s.settings.session_id = session;
    model::TrackMix mix;
    mix.track = 11;
    mix.solo = solo;
    s.mix.tracks.push_back(mix);
    return s;
}

void service_and_commands() {
    constexpr uint64_t kPeriod = 1'000'000'000ull / api::kBalanceEventsPerSecond;
    BalanceTap tap;
    tap.prepare(kRate, kBlock, 2, 1);
    Transport transport(kRate);
    BalanceService service(tap, transport, kRate);
    CommandRegistry reg;
    install_balance_commands(reg, service);
    CHECK(reg.implemented(api::kCommandBalanceAnalysisSet) &&
          reg.implemented(api::kCommandBalanceAnalysisReset));
    const auto run = [&reg](const char* id, const char* argument) {
        CommandContext c;
        c.argument = argument;
        std::string why;
        const DispatchResult r = reg.dispatch(id, c, why);
        CHECK(r == DispatchResult::Ok || !why.empty());
        return r;
    };
    const char* const set = api::kCommandBalanceAnalysisSet;
    const char* const reset = api::kCommandBalanceAnalysisReset;

    api::BalanceSpectra m;
    uint64_t now = 1;
    service.follow(doc("s1", false));
    CHECK(!service.due(now, m) && !tap.enabled());   // off
    CHECK(run(reset, "") == DispatchResult::Ok);     // and a reset then is harmless
    CHECK(run(set, "perhaps") == DispatchResult::Failed && !service.enabled());
    CHECK(run(set, "on") == DispatchResult::Ok && tap.enabled());

    // At once, then a period apart.
    CHECK(service.due(now, m) && m.state == api::BalanceState::Stopped && m.frames == 0 &&
          m.sources.empty());
    CHECK(!service.due(now + kPeriod - 1, m));
    now += kPeriod;
    CHECK(service.due(now, m));

    const auto state = [&]() {
        now += kPeriod;
        CHECK(service.due(now, m));
        return m.state;
    };
    transport.set_state(TransportState::Rolling);
    CHECK(state() == api::BalanceState::Running);
    service.follow(doc("s1", true));
    CHECK(state() == api::BalanceState::PausedSolo);
    // The mix entry of a removed track keeps its solo; it mutes nothing.
    service.follow(doc("s1", true, true));
    CHECK(state() == api::BalanceState::Running);
    transport.set_state(TransportState::Recording);
    CHECK(state() == api::BalanceState::PausedRecording);
    transport.set_state(TransportState::Rolling);

    // Its own thread measures; the wait is on what it has averaged.
    Feeder feed(tap);
    feed.frames(kCurveFft + 2 * kCurveHop, 0.5f);
    for (int i = 0; i < 10000 && m.frames < 3; ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
        state();
    }
    CHECK(m.frames == 3 && m.master[point_of(1000.0)] > 0.1);
    const uint32_t generation = m.generation;

    // Off says nothing and forgets nothing.
    CHECK(run(set, "off") == DispatchResult::Ok && !tap.enabled());
    now += kPeriod;
    CHECK(!service.due(now, m));
    CHECK(run(set, "on") == DispatchResult::Ok);
    CHECK(service.due(now, m) && m.frames == 3 && m.generation == generation);

    // A reset is told at once.
    CHECK(run(reset, "now") == DispatchResult::Failed);
    CHECK(run(reset, "") == DispatchResult::Ok);
    CHECK(service.due(now, m) && m.frames == 0 && m.generation != generation);

    // Another session starts its own averages; the same one does not.
    const uint32_t second = m.generation;
    service.follow(doc("s1", false));
    CHECK(state() == api::BalanceState::Running && m.generation == second);
    service.follow(doc("s2", false));
    CHECK(service.due(now, m) && m.generation != second);
}

void through_the_server() {
    namespace fs = std::filesystem;
    const fs::path dir = fs::temp_directory_path() / "sonora_test_balance_analysis";
    fs::remove_all(dir);
    {
        SessionConfig cfg;
        cfg.dir = dir.string();
        cfg.track_count = 2;
        cfg.ring_seconds = 1.0;
        Session session(cfg);
        CHECK(session.create_dirs());
        InProcessEngine engine(session, nullptr);
        std::string error;
        CHECK(engine.connect(error));
        api::SetBalanceAnalysis on;
        on.enabled = true;
        const uint64_t seq = engine.send(api::balance_analysis_request(on));
        bool ok = false;
        bool got = false;
        api::Inbox inbox;
        for (int i = 0; i < 10000 && !(ok && got); ++i) {
            inbox.clear();
            engine.poll(inbox);
            for (const api::CommandReply& r : inbox.replies) {
                ok = ok || (r.seq == seq && r.result == DispatchResult::Ok);
            }
            for (const api::BalanceSpectra& b : inbox.balance) {
                got = got || (b.state == api::BalanceState::Stopped && b.frames == 0);
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        CHECK(ok && got);
        CHECK(session.balance_tap().enabled());
        engine.shutdown();
        CHECK(!session.balance_tap().enabled());
    }
    std::error_code ec;
    fs::remove_all(dir, ec);
}

}  // namespace

int main() {
    analyser_measures_the_master();
    sources_share_the_masters_windows();
    a_full_ring_is_counted();
    a_rate_the_grid_does_not_fit();
    service_and_commands();
    through_the_server();
    if (failures != 0) {
        std::fprintf(stderr, "%d check(s) failed\n", failures);
        return 1;
    }
    std::puts("balance analysis: ok");
    return 0;
}
