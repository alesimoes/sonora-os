// SPDX-License-Identifier: GPL-3.0-or-later
#include "demo_session.h"

#include <QTimer>
#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>

#include "sonora/api/fake_engine.h"
#include "sonora/api/plugin_files.h"
#include "sonora/model/operations.h"
#include "timeline_document.h"

namespace sonora::ui {

// The demo session's aux buses and sends (ADR-0022), on any engine: a
// reverb and a delay bus, most tracks sending to the reverb post-fader,
// one pre-fader send to the delay, and the delay feeding the reverb, so the
// Mix window shows each kind of send; and a Drums bus its first two tracks
// output to.
void add_demo_sends(model::Snapshot& s) {
    const auto apply = [&s](const model::Operation& op) {
        model::Snapshot after;
        std::string why;
        if (model::apply(s, op, after, why)) {
            s = std::move(after);
        } else {
            std::fprintf(stderr, "sonora-ui: the demo sends: %s\n", why.c_str());
        }
    };
    const model::Id verb = s.next_id;
    apply(model::AddBus{verb, "Verb", model::BusMix{0, -4.0f, 0.0f, false}});
    const model::Id delay = s.next_id;
    apply(model::AddBus{delay, "Delay", model::BusMix{0, -8.0f, 0.0f, false}});
    const auto send = [&](model::Id strip, uint8_t slot, model::Id bus, float db, bool pre) {
        model::AddSend op;
        op.strip = strip;
        op.send = s.next_id;
        op.slot = slot;
        op.bus = bus;
        op.mix.level_db = db;
        op.mix.pre = pre;
        apply(op);
    };
    const auto& tracks = s.edit->tracks;
    std::vector<model::Id> audio;
    for (const auto& t : tracks) {
        if (t->kind != model::TrackKind::Midi) audio.push_back(t->id);
    }
    for (std::size_t i = 0; i < audio.size() && i < 6; ++i) {
        send(audio[i], 0, verb, -12.0f + static_cast<float>(i), false);
    }
    if (audio.size() > 3) send(audio[3], 1, delay, -10.0f, true);
    send(delay, 0, verb, -6.0f, false);
    // A subgroup (ADR-0024): the first two tracks output to a Drums bus,
    // which plays on the Master.
    const model::Id drums = s.next_id;
    apply(model::AddBus{drums, "Drums", model::BusMix{}});
    for (std::size_t i = 0; i < audio.size() && i < 2; ++i) apply(model::SetOutput{audio[i], drums});
}

// The demo session's inserts, on the fake engine's catalog (fake_catalog()):
// a few plugins on the drums, the bass and the vocal; one bypassed, one
// inactive, one whose plugin is not installed. Returns the insert the demo
// scripts a crash for, so the Mix window shows a fault.
// The cabinet as the plugin host describes it (plugins/native/cab, state
// version 2): Output, Mix, and the Trim and Normalise toggles. Only the
// scene "mix-panel-cab" adds it, to show those two switches in the generic editor.
api::PluginInfo demo_cabinet_info() {
    api::PluginInfo c;
    c.format = api::PluginFormat::Lv2;
    c.id = "urn:sonora:cab";
    c.name = "AS Cab";
    c.vendor = "Sonora";
    c.version = "1.0.0";
    c.categories = {"Amp"};
    c.inputs = c.outputs = 1;
    const auto param = [&c](const char* key, const char* name, float lo, float hi, float def,
                            uint32_t flags, const char* unit, uint32_t steps) {
        api::PluginParam p;
        p.index = static_cast<uint32_t>(c.params.size());
        p.key = key;
        p.name = name;
        p.min = lo;
        p.max = hi;
        p.default_value = def;
        p.flags = flags;
        p.unit = unit;
        p.steps = steps;
        c.params.push_back(std::move(p));
    };
    param("output", "Output", -24.0f, 12.0f, 0.0f, api::kParamAutomatable, "dB", 0);
    param("mix", "Mix", 0.0f, 100.0f, 100.0f, api::kParamAutomatable, "%", 0);
    param("trim", "Trim", 0.0f, 1.0f, 0.0f, api::kParamToggle, "", 2);
    param("normalise", "Normalise", 0.0f, 1.0f, 0.0f, api::kParamToggle, "", 2);
    return c;
}

void add_demo_cabinet(model::Snapshot& s) {
    if (s.edit->tracks.size() < 5) return;
    const api::PluginInfo info = demo_cabinet_info();
    model::AddInsert op;
    op.track = s.edit->tracks[4]->id;
    op.insert = s.next_id;
    op.slot = 0;
    op.plugin.format = model::PluginFormat::Lv2;
    op.plugin.id = info.id;
    op.plugin.name = info.name;
    op.plugin.version = info.version;
    op.params = {{"trim", 1.0f}};
    model::Snapshot after;
    std::string why;
    if (model::apply(s, op, after, why)) {
        s = std::move(after);
    } else {
        std::fprintf(stderr, "sonora-ui: the demo cabinet: %s\n", why.c_str());
    }
}

model::Id add_demo_inserts(model::Snapshot& s) {
    const auto catalog = api::testing::fake_catalog();
    const auto ref = [&catalog](std::size_t i) {
        model::PluginRef r;
        r.format = catalog[i].format == api::PluginFormat::Vst3 ? model::PluginFormat::Vst3
                                                                : model::PluginFormat::Lv2;
        r.id = catalog[i].id;
        r.name = catalog[i].name;
        r.version = catalog[i].version;
        return r;
    };
    constexpr std::size_t kGain = 0, kComp = 2;
    model::Id crashed = 0;
    const auto apply = [&s](const model::Operation& op) {
        model::Snapshot after;
        std::string why;
        if (model::apply(s, op, after, why)) {
            s = std::move(after);
        } else {
            std::fprintf(stderr, "sonora-ui: the demo inserts: %s\n", why.c_str());
        }
    };
    const auto add = [&](std::size_t track, uint8_t slot, model::PluginRef plugin,
                         std::vector<model::ParamValue> params = {}) {
        if (track >= s.edit->tracks.size()) return model::Id{0};
        model::AddInsert op;
        op.track = s.edit->tracks[track]->id;
        op.insert = s.next_id;
        op.slot = slot;
        op.plugin = std::move(plugin);
        op.params = std::move(params);
        apply(op);
        return op.insert;
    };
    add(0, 0, ref(kComp), {{"0", 0.32f}, {"1", 0.6f}, {"7", 0.5f}});
    add(0, 1, ref(kGain), {{"gain", -3.0f}});
    add(1, 0, ref(kGain), {{"gain", 2.5f}});
    apply(model::SetInsertBypass{add(1, 1, ref(kComp)), true});
    apply(model::SetInsertActive{add(2, 0, ref(kGain)), false});
    crashed = add(3, 0, ref(kComp));
    add(8, 0, ref(kComp), {{"0", 0.4f}, {"1", 0.3f}});
    add(9, 0, ref(kGain));
    add(14, 0, ref(kComp), {{"0", 0.28f}, {"1", 0.45f}, {"7", 1.0f}});
    add(14, 1, ref(kGain), {{"gain", 1.5f}});
    apply(model::SetInsertBypass{add(14, 2, ref(kGain)), true});
    model::PluginRef missing;
    missing.format = model::PluginFormat::Lv2;
    missing.id = "urn:example:plate-reverb";
    missing.name = "Plate Reverb";
    missing.version = "1.4.0";
    add(15, 0, missing);
    return crashed;
}

// A tempo map for the demo, for the Transport window's screenshot: 120 bpm
// 4/4 to bar 17, 96 bpm from there, 3/4 at 96 from bar 25. Regions stay
// where they are in samples (session-format.md, "tempo"); only the bar
// lines move.
void add_demo_tempo_map(model::Snapshot& s) {
    const model::Frames rate = s.settings.sample_rate;
    const model::Frames bar120 = rate * 2;       // 4 beats at 120 bpm
    const model::Frames bar96 = rate * 5 / 2;    // 4 beats at 96 bpm
    model::SetSettings op;
    op.settings = s.settings;
    op.settings.tempo = {model::TempoEntry{0, 120.0f, {{4, 4}}},
                         model::TempoEntry{16 * bar120, 96.0f, {{4, 4}}},
                         model::TempoEntry{16 * bar120 + 8 * bar96, 96.0f, {{3, 4}}}};
    model::Snapshot after;
    std::string why;
    if (model::apply(s, op, after, why)) {
        s = std::move(after);
        s.revision = 0;
    } else {
        std::fprintf(stderr, "sonora-ui: the demo tempo map: %s\n", why.c_str());
    }
}

void start_demo(QGuiApplication& app, const Options& opt, ShotContext scene, api::testing::FakeEngine* fake,
                model::Id demo_crash) {
    for (int t = 0; t < 8 && t < opt.tracks; ++t) scene.model.invoke(QStringLiteral("track.toggle_arm"), t);
    // Not in a scene that says so (ShotScene::take), nor under --open: a
    // session does not open over a take.
    if ((opt.scene == nullptr || opt.scene->take) && opt.open_file.isEmpty() && opt.demo_take) {
        scene.model.invoke(QStringLiteral("transport.record"), -1);
    }
    // Once the window has its size: the whole session in view, and the
    // snare's second region selected, so a screenshot shows what a
    // selected region looks like.
    QTimer::singleShot(200, &app, [scene_at_start = scene, &session = scene.session, &model = scene.model, &opt,
                                   fake, demo_crash]() {
        // The fake engine has the demo session by now; a crash on Tom 1's
        // compressor shows what a fault looks like.
        if (fake != nullptr && demo_crash != 0) {
            fake->script_insert_fault(
                demo_crash, "its host crashed (SIGSEGV); the chain plays dry until Retry");
        }
        ShotContext scene = scene_at_start;
        if (opt.scene != nullptr && opt.scene->setup) opt.scene->setup(scene);
        model.invoke(QStringLiteral("zoom.fit_session"), -1);
        // A session with no track yet (a real engine that has not taken the
        // demo): nothing to select, and the scene's hook still runs.
        const int track = std::min(1, session.trackCount() - 1);
        const model::Playlist* p = nullptr;
        if (track >= 0) {
            p = active_playlist(session.controller().snapshot().edit->tracks[static_cast<std::size_t>(track)].get());
            if (p && p->regions.size() > 1) session.controller().select_region(p->regions[1].id);
            model.invoke(QStringLiteral("track.select"), track);
        }
        scene.track = track;
        scene.playlist = p;
        if (opt.scene != nullptr && opt.scene->apply) opt.scene->apply(scene);
    });
}

}  // namespace sonora::ui
