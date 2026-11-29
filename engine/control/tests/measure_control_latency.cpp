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
#include "measure_control_rig.h"

namespace {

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
