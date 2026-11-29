// SPDX-License-Identifier: GPL-3.0-or-later
//
// measure_control_latency, the hosted part: a bypass, a parameter and chain
// edits against a real plug-in host.
#include "measure_control_rig.h"

namespace {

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

}  // namespace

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
