// SPDX-License-Identifier: GPL-3.0-or-later
//
// From a control to the sound, with the transport Rolling, on drivers/fake:
// how long the control thread takes to answer, and in which block (128
// frames at 48 kHz, 2.67 ms) the change is in the output. Not run by ctest:
// the times depend on the machine. Built with the tests so it cannot rot.
//
//   measure_control_latency [--host HOST --bundle BUNDLE] [--only mix|edits|hosted]
//                           [--plugin URI]
//
//   mix     a live fader move (ParameterChange) and a mute (SetMix): the
//           reply, and the frame of the output where it starts and settles.
//   edits   on T tracks x R regions: a structural edit (SetTrackName) from
//           its request to its plan built and playing, and a burst of
//           insert bypasses and parameter sets (document operations): how
//           long the control thread is taken, and how many plans it built.
//   hosted  with a real sonora-plugin-host: a live plug-in parameter and a
//           bypass to the sound, and adding, moving, switching off and
//           removing an insert while it plays: when the reply, the host and
//           the plan that plays it came, and how many blocks went quiet.
//           --plugin: the insert added is that mono LV2 plug-in (one of
//           --bundle's, a Sonora native say) instead of the test one.
//
// What it does not see: the client's own time, the socket (the engine is in
// process here), and everything after the engine's output (the server's
// quantum, the converter).
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

#include "heard_rig.h"
#include "sonora/api/state_block.h"

namespace {

namespace model = sonora::model;
using heard::Player;
using mix_move::Rig;
using Clock = std::chrono::steady_clock;

double ms_since(Clock::time_point t0) {
    return std::chrono::duration<double, std::milli>(Clock::now() - t0).count();
}

struct Stats {
    std::vector<double> v;
    void add(double x) { v.push_back(x); }
    double at(double q) {
        if (v.empty()) return 0.0;
        std::sort(v.begin(), v.end());
        return v[std::min(v.size() - 1, static_cast<std::size_t>(q * static_cast<double>(v.size())))];
    }
};

mix_move::fs::path temp(const std::string& name) {
    const auto d = mix_move::fs::temp_directory_path() / name;
    mix_move::fs::remove_all(d);
    return d;
}

bool fail(const char* what) {
    std::fprintf(stderr, "FAIL: %s\n", what);
    return false;
}

// --- mix -------------------------------------------------------------------

// Blocks run until one is all silence (`silent`) or holds a sample that is
// not: the frames from the first of them to where the sound ended or began.
int frames_until(Player& play, bool silent) {
    int frames = 0;
    for (int n = 0; n < 64; ++n) {
        if (!play.block()) return -1;
        const std::vector<float>& b = play.left;
        std::size_t first = b.size(), last = b.size();
        for (std::size_t i = 0; i < b.size(); ++i) {
            if (b[i] == 0.0f) continue;
            if (first == b.size()) first = i;
            last = i;
        }
        if (!silent && first != b.size()) return frames + static_cast<int>(first);
        if (silent && first == b.size()) return frames;
        if (silent) frames = static_cast<int>((n + 1) * b.size()) - static_cast<int>(b.size() - 1 - last);
        else frames += static_cast<int>(b.size());
    }
    return -1;
}

bool measure_mix() {
    Rig rig(temp("sonora_measure_latency_mix"), 1, 8000);
    if (!rig.ok || !rig.roll()) return fail("the mix rig did not roll");
    Player play(rig);
    for (int i = 0; i < 16; ++i) play.block();
    if (heard::peak(play.left) < 0.25f * heard::kSourcePeak) return fail("nothing is heard");
    Stats fader_reply, mute_reply;
    int fader_off = 0, fader_on = 0, mute_off = 0, mute_on = 0;
    const auto ride = [&](float value) {
        sonora::api::ParameterChange c;
        c.track = 0;
        c.param = sonora::api::ParamId::Gain;
        c.value = value;
        c.gesture = sonora::api::Gesture::Move;
        const auto t0 = Clock::now();
        const bool ok = rig.await(rig.engine->send(c)) != nullptr;
        fader_reply.add(ms_since(t0));
        return ok;
    };
    const auto mute = [&](bool on) {
        model::SetMix op = mix_move::set_mix(rig.start, 0, 0.0f, 0.0f);
        op.mix.mute = on;
        const auto t0 = Clock::now();
        const bool ok = rig.apply(op);
        mute_reply.add(ms_since(t0));
        return ok;
    };
    for (int i = 0; i < 20; ++i) {
        if (!ride(0.0f)) return fail("a fader move was not answered");
        fader_off = std::max(fader_off, frames_until(play, true));
        if (!ride(1.0f)) return fail("a fader move was not answered");
        fader_on = std::max(fader_on, frames_until(play, false));
        for (int k = 0; k < 4; ++k) play.block();
        if (!mute(true)) return fail("a mute was refused");
        mute_off = std::max(mute_off, frames_until(play, true));
        if (!mute(false)) return fail("an unmute was refused");
        mute_on = std::max(mute_on, frames_until(play, false));
        for (int k = 0; k < 8; ++k) play.block();
    }
    std::printf("mix, 1 track rolling, quantum %u (%.2f ms):\n", mix_move::kQuantum,
                1000.0 * mix_move::kQuantum / mix_move::kRate);
    std::printf("  fader move (ParameterChange): reply p50 %.3f ms, p99 %.3f ms; from the next "
                "block, silent after %d frames, heard again after %d\n",
                fader_reply.at(0.5), fader_reply.at(0.99), fader_off, fader_on);
    std::printf("  mute (SetMix): reply p50 %.3f ms, p99 %.3f ms; from the next block, silent "
                "after %d frames, heard again after %d\n",
                mute_reply.at(0.5), mute_reply.at(0.99), mute_off, mute_on);
    return rig.session.playback_misses() == 0 || fail("the reader fell behind");
}

// --- edits -----------------------------------------------------------------

// Blocks at the quantum's pace on a thread of its own, so the control
// thread's publish gate sees a session that plays while the caller times
// requests. Nothing here reads the output.
struct Pacer {
    Rig& rig;
    std::atomic<bool> stop{false};
    std::thread thread;
    explicit Pacer(Rig& r) : rig(r) {
        thread = std::thread([this] {
            Player play(rig, true);
            while (!stop.load()) play.block();
        });
    }
    ~Pacer() {
        stop.store(true);
        thread.join();
    }
};

bool measure_edits(int tracks, int regions, bool apart, int renames, int values) {
    model::Id insert = 0;
    const auto edit = [&](model::Snapshot& s) {
        insert = heard::add_gain_insert(s, 0, 0.0f);
        if (!apart) return;
        // Each track's regions 7 frames after the track before: no two
        // tracks share a segment edge, as tracks edited one by one.
        auto e = std::make_shared<model::EditState>(*s.edit);
        for (std::size_t t = 0; t < e->tracks.size(); ++t) {
            auto track = std::make_shared<model::TrackEdit>(*e->tracks[t]);
            for (auto& pp : track->playlists) {
                auto pl = std::make_shared<model::Playlist>(*pp);
                for (model::Region& r : pl->regions) r.position += static_cast<int64_t>(7 * t);
                pp = pl;
            }
            e->tracks[t] = track;
        }
        s.edit = e;
    };
    Rig rig(temp("sonora_measure_latency_edits"), tracks, regions, edit);
    if (!rig.ok || insert == 0 || !rig.roll() || !rig.sync()) return fail("the edits rig did not roll");
    Pacer pacer(rig);
    Stats reply, built, playing;
    for (int i = 0; i < renames; ++i) {
        const sonora::PlaybackPlan* const before = rig.session.plans().current();
        model::SetTrackName op;
        op.track = rig.start.edit->tracks[0]->id;
        op.name = "t" + std::to_string(i);
        const auto t0 = Clock::now();
        if (rig.await(rig.submit(model::Operation{op})) == nullptr) return fail("no reply");
        reply.add(ms_since(t0));
        if (!rig.sync()) return fail("no sync");
        built.add(ms_since(t0));
        for (int n = 0; n < 600000 && rig.session.plans().current() == before; ++n) {
            std::this_thread::sleep_for(std::chrono::microseconds(100));
        }
        if (rig.session.plans().current() == before) return fail("the plan never played");
        playing.add(ms_since(t0));
    }
    const auto burst = [&](bool bypass, double& ms, uint64_t& plans) {
        if (!rig.sync()) return false;
        const uint64_t before = rig.plans();
        const auto t0 = Clock::now();
        uint64_t last = 0;
        for (int i = 0; i < values; ++i) {
            model::Operation op{model::SetInsertBypass{insert, i % 2 == 0}};
            if (!bypass) {
                model::SetInsertParams set;
                set.insert = insert;
                set.params.push_back({"gain", -0.25f * static_cast<float>(i)});
                op = model::Operation{set};
            }
            last = rig.submit(op);
        }
        if (rig.await(last) == nullptr || !rig.sync()) return false;
        ms = ms_since(t0);
        plans = rig.plans() - before;
        return true;
    };
    double bypass_ms = 0.0, params_ms = 0.0;
    uint64_t bypass_plans = 0, params_plans = 0;
    if (!burst(true, bypass_ms, bypass_plans) || !burst(false, params_ms, params_plans)) {
        return fail("a burst of insert values was not answered");
    }
    std::printf("edits, %d x %d %s, rolling:\n", tracks, regions,
                apart ? "(tracks cut apart)" : "(tracks cut together)");
    std::printf("  structural edit (SetTrackName): reply p50 %.2f ms, plan built %.1f ms, "
                "plan playing %.1f ms (worst %.1f)\n",
                reply.at(0.5), built.at(0.5), playing.at(0.5), playing.at(1.0));
    std::printf("  %d insert bypasses: control thread taken %.1f ms, %llu plans built\n", values,
                bypass_ms, static_cast<unsigned long long>(bypass_plans));
    std::printf("  %d insert parameter sets: control thread taken %.1f ms, %llu plans built\n",
                values, params_ms, static_cast<unsigned long long>(params_plans));
    return true;
}

// --- hosted ----------------------------------------------------------------

struct Hosted {
    Rig& rig;
    Player& play;
    float loud = 0.25f * heard::kSourcePeak;
    float quiet = 0.01f * heard::kSourcePeak;

    uint32_t running() {
        const auto t = rig.engine->state().track(0);
        uint32_t mask = 0;
        for (uint32_t s = 0; s < sonora::api::kInsertSlots; ++s) {
            if ((t.inserts[s].flags & sonora::api::kInsertRunning) != 0) mask |= 1u << s;
        }
        return mask;
    }
    uint32_t misses() {
        const auto t = rig.engine->state().track(0);
        uint32_t n = 0;
        for (uint32_t s = 0; s < sonora::api::kInsertSlots; ++s) n += t.inserts[s].misses;
        return n;
    }
    // Blocks until one is loud, or one is quiet with no block of the chain's
    // missed (silence the plug-in made, not a host that was late).
    int blocks_until(bool want_loud) {
        uint32_t missed = misses();
        return play.until(
            [&](Player& p) {
                const uint32_t now = misses();
                const bool clean = now == missed;
                missed = now;
                const float pk = heard::peak(p.left);
                return want_loud ? pk > loud : (pk < quiet && clean);
            },
            2000);
    }

    // `send` asks; the blocks after it are watched until nothing has moved
    // for 300 of them (0.8 s), and each thing that moved is printed with
    // its time since the request.
    template <typename Send>
    bool watch(const char* what, Send send) {
        if (!rig.sync()) return false;
        const uint64_t plans_before = rig.plans();
        const sonora::PlaybackPlan* plan = rig.session.plans().current();
        uint32_t mask = running();
        uint32_t latency = rig.engine->state().track(0).latency_frames;
        const uint32_t missed_before = misses();
        std::printf("  %s:\n", what);
        const auto t0 = Clock::now();
        const uint64_t seq = send();
        bool replied = false;
        int idle = 0, gaps = 0, silent = 0;
        double gap_from = 0.0, gap_to = 0.0, bound = 0.0;
        double last = 0.0;
        for (int n = 0; n < 6000 && idle < 300; ++n, ++idle) {
            if (!play.block()) return false;
            const double t = ms_since(t0);
            if (const float pk = heard::peak(play.left); pk < loud) {
                if (gaps++ == 0) gap_from = t;
                gap_to = t;
                if (pk == 0.0f) ++silent;
            }
            if (!replied) {
                if (const auto* r = rig.find(seq)) {
                    replied = true;
                    std::printf("    +%7.1f ms  reply%s%s\n", t,
                                r->result == sonora::DispatchResult::Ok ? "" : ": ",
                                r->message.c_str());
                    idle = 0;
                    last = t;
                }
            }
            if (const sonora::PlaybackPlan* now = rig.session.plans().current(); now != plan) {
                plan = now;
                std::printf("    +%7.1f ms  a new plan plays\n", t);
                idle = 0;
                last = t;
            }
            if (const uint32_t now = running(); now != mask) {
                std::printf("    +%7.1f ms  slots running 0x%x -> 0x%x\n", t, mask, now);
                bound = t;
                mask = now;
                idle = 0;
                last = t;
            }
            if (const uint32_t now = rig.engine->state().track(0).latency_frames; now != latency) {
                std::printf("    +%7.1f ms  track latency %u -> %u frames\n", t, latency, now);
                bound = t;
                latency = now;
                idle = 0;
                last = t;
            }
        }
        if (!replied || !rig.sync()) return false;
        std::printf("    new chain bound +%.1f ms; settled (old host let go) +%.1f ms; %llu plans "
                    "built; %u chain blocks missed; %d blocks below level",
                    bound, last, static_cast<unsigned long long>(rig.plans() - plans_before),
                    misses() - missed_before, gaps);
        if (gaps != 0) {
            std::printf(" (%d of them silent), from +%.1f to +%.1f ms", silent, gap_from, gap_to);
        }
        std::printf("\n");
        return true;
    }
};

bool measure_hosted(const std::string& host, const std::vector<std::string>& bundles,
                    const std::string& plugin) {
    sonora::EngineControlServer::Options opts;
    opts.plugin_host = host;
    opts.plugin_bundles = bundles;
    // A plug-in no chain has started is added from the scan's catalog.
    opts.plugin_scan_at_start = !plugin.empty();
    model::Id a = 0;
    // 80 s of source at the quantum's pace.
    Rig rig(temp("sonora_measure_latency_hosted"), 1, 16000,
            [&](model::Snapshot& s) { a = heard::add_gain_insert(s, 0, 0.0f); }, 0, opts);
    if (!rig.ok || a == 0) return fail("the hosted rig did not start");
    Player play(rig, true);
    Hosted h{rig, play};
    const int up = play.until(
        [&](Player&) {
            return h.running() != 0 && rig.engine->state().track(0).latency_frames != 0;
        },
        8000);
    if (up < 0) return fail("the plug-in host never ran");
    if (!rig.roll() || h.blocks_until(true) < 0) return fail("the chain is not heard");
    std::printf("hosted, 1 track with one insert, rolling (the session's first host was up "
                "after %d blocks, %.0f ms):\n",
                up, up * 1000.0 * mix_move::kQuantum / mix_move::kRate);

    Stats reply;
    int down_max = 0, up_max = 0, down_min = 1 << 30, up_min = 1 << 30;
    const auto param = [&](float db) {
        sonora::api::PluginParameterChange c;
        c.insert = a;
        c.key = "gain";
        c.value = db;
        const auto t0 = Clock::now();
        const bool ok = rig.await(rig.engine->send(c)) != nullptr;
        reply.add(ms_since(t0));
        return ok;
    };
    for (int i = 0; i < 20; ++i) {
        if (!param(-90.0f)) return fail("a plug-in parameter was not answered");
        const int d = h.blocks_until(false);
        if (!param(0.0f)) return fail("a plug-in parameter was not answered");
        const int u = h.blocks_until(true);
        if (d < 0 || u < 0) return fail("a plug-in parameter was never heard");
        down_max = std::max(down_max, d), down_min = std::min(down_min, d);
        up_max = std::max(up_max, u), up_min = std::min(up_min, u);
    }
    std::printf("  live plug-in parameter (PluginParameterChange): reply p50 %.3f ms, p99 %.3f "
                "ms; heard %d to %d blocks after the reply (down), %d to %d (up)\n",
                reply.at(0.5), reply.at(0.99), down_min, down_max, up_min, up_max);

    if (!param(-90.0f) || h.blocks_until(false) < 0) return fail("the gain did not come down");
    if (!rig.sync()) return fail("no sync");
    const uint64_t plans_before = rig.plans();
    Stats bypass_reply, bypass_free;
    int on_max = 0, off_max = 0;
    for (int i = 0; i < 20; ++i) {
        for (const bool on : {true, false}) {
            const auto t0 = Clock::now();
            if (!rig.apply(model::Operation{model::SetInsertBypass{a, on}})) return fail("bypass");
            bypass_reply.add(ms_since(t0));
            if (!rig.sync()) return fail("no sync");
            bypass_free.add(ms_since(t0));
            const int n = h.blocks_until(on);
            if (n < 0) return fail("a bypass was never heard");
            (on ? on_max : off_max) = std::max(on ? on_max : off_max, n);
        }
    }
    if (!rig.sync()) return fail("no sync");
    std::printf("  bypass (SetInsertBypass): reply p50 %.3f ms, control thread free again p50 "
                "%.3f ms, p99 %.3f ms; heard at most %d blocks after (on), %d (off); %llu plans "
                "built for 40\n",
                bypass_reply.at(0.5), bypass_free.at(0.5), bypass_free.at(0.99), on_max, off_max,
                static_cast<unsigned long long>(rig.plans() - plans_before));
    if (!param(0.0f) || h.blocks_until(true) < 0) return fail("the gain did not come back");

    const model::Id track = rig.start.edit->tracks[0]->id;
    model::Id b = rig.start.next_id;
    const auto add_b = [&] {
        model::AddInsert op = heard::gain_insert(track, b, 1, 0.0f);
        if (!plugin.empty()) {
            op.plugin = model::PluginRef{model::PluginFormat::Lv2, plugin, plugin, ""};
            op.params.clear();
        }
        return model::Operation{op};
    };
    if (!plugin.empty()) {
        // Once before the watched run: refused until the scan has it, then
        // its first load of the run (the probe, the library off the disk).
        bool added = false;
        for (int n = 0; n < 4000 && !added; ++n) {
            const auto* r = rig.await(rig.submit(add_b()));
            added = r != nullptr && r->result == sonora::DispatchResult::Ok;
            for (int k = 0; k < 8 && !added; ++k) play.block();
        }
        if (!added) return fail("the scan never offered the plug-in");
        const auto t0 = Clock::now();
        if (play.until([&](Player&) { return (h.running() & 2u) != 0; }, 8000) < 0) {
            return fail("the plug-in never ran");
        }
        std::printf("  %s, first load of the run: running %.1f ms after its reply\n",
                    plugin.c_str(), ms_since(t0));
        if (!rig.apply(model::Operation{model::RemoveInsert{b}})) return fail("remove");
        for (int k = 0; k < 400; ++k) play.block();
        ++b;
    }
    bool ok = true;
    ok = ok && h.watch("rename the track (SetTrackName: a plan with the same chain)", [&] {
        return rig.submit(model::Operation{model::SetTrackName{track, "renamed"}});
    });
    ok = ok && h.watch("add a second insert (AddInsert, slot B)", [&] {
        return rig.submit(add_b());
    });
    ok = ok && h.watch("reorder (MoveInsert, slot A to slot E, after B)", [&] {
        return rig.submit(model::Operation{model::MoveInsert{a, track, 4}});
    });
    ok = ok && h.watch("switch one off (SetInsertActive false)", [&] {
        return rig.submit(model::Operation{model::SetInsertActive{b, false}});
    });
    ok = ok && h.watch("switch it on again (SetInsertActive true)", [&] {
        return rig.submit(model::Operation{model::SetInsertActive{b, true}});
    });
    ok = ok && h.watch("remove one (RemoveInsert)", [&] {
        return rig.submit(model::Operation{model::RemoveInsert{b}});
    });
    ok = ok && h.watch("remove the last (RemoveInsert)", [&] {
        return rig.submit(model::Operation{model::RemoveInsert{a}});
    });
    if (!ok) return fail("an insert edit was not answered");
    return rig.session.playback_misses() == 0 || fail("the reader fell behind");
}

}  // namespace

int main(int argc, char** argv) {
    std::string host, only, plugin;
    std::vector<std::string> bundles;
    for (int i = 1; i + 1 < argc; i += 2) {
        if (std::strcmp(argv[i], "--host") == 0) host = argv[i + 1];
        else if (std::strcmp(argv[i], "--bundle") == 0) bundles.push_back(argv[i + 1]);
        else if (std::strcmp(argv[i], "--only") == 0) only = argv[i + 1];
        else if (std::strcmp(argv[i], "--plugin") == 0) plugin = argv[i + 1];
    }
    const auto wanted = [&](const char* part) { return only.empty() || only == part; };
    bool ok = true;
    if (wanted("mix")) ok = measure_mix() && ok;
    if (wanted("edits")) {
        ok = measure_edits(8, 200, false, 10, 50) && ok;
        ok = measure_edits(32, 200, false, 10, 50) && ok;
        ok = measure_edits(32, 200, true, 10, 50) && ok;
        ok = measure_edits(100, 200, false, 4, 10) && ok;
        ok = measure_edits(100, 200, true, 4, 10) && ok;
    }
    if (wanted("hosted")) {
        if (host.empty()) {
            std::printf("hosted: not run (no --host and --bundle)\n");
        } else {
            ok = measure_hosted(host, bundles, plugin) && ok;
        }
    }
    return ok ? 0 : 1;
}
